#include "pch.h"
#include "Game/World/NavmeshManager.h"
#include "DetourCommon.h"
#include <cstdlib>

static const int NAVMESHSET_MAGIC = 'M' << 24 | 'S' << 16 | 'E' << 8 | 'T';
static const int NAVMESHSET_VERSION = 1;

NavmeshManager::NavmeshManager()
{
	_filter.setIncludeFlags(0xFFFF);
	_filter.setExcludeFlags(0);
}

NavmeshManager::~NavmeshManager()
{
	// _navMesh는 Room들이 공유하므로 마지막 참조가 사라질 때 shared_ptr이 해제한다. 쿼리는 Room마다 따로 가진다.
	if (_navQuery) dtFreeNavMeshQuery(_navQuery);
}

namespace
{
	// 같은 경로의 네비메시는 한 번만 읽고 모든 Room이 읽기 전용으로 공유한다. (dtNavMesh는 읽기 전용이면 스레드 안전)
	struct SharedNavData
	{
		shared_ptr<dtNavMesh> mesh;
		float minX = 0.f, maxX = 0.f, minY = 0.f, maxY = 0.f;
	};
	mutex GNavCacheMutex;
	unordered_map<string, SharedNavData> GNavCache;
}

bool NavmeshManager::LoadNavMesh(const std::string& path, float& outMinX, float& outMaxX, float& outMinY, float& outMaxY)
{
	{
		lock_guard<mutex> lock(GNavCacheMutex);

		auto it = GNavCache.find(path);
		if (it == GNavCache.end())
		{
			SharedNavData data;
			if (!LoadNavMeshFile(path, data.mesh, data.minX, data.maxX, data.minY, data.maxY))
				return false;
			it = GNavCache.emplace(path, std::move(data)).first;
		}

		_navMesh = it->second.mesh;
		outMinX = it->second.minX;
		outMaxX = it->second.maxX;
		outMinY = it->second.minY;
		outMaxY = it->second.maxY;
	}

	_navQuery = dtAllocNavMeshQuery();
	_navQuery->init(_navMesh.get(), 2048);
	return true;
}

bool NavmeshManager::LoadNavMeshFile(const std::string& path, shared_ptr<dtNavMesh>& outMesh, float& outMinX, float& outMaxX, float& outMinY, float& outMaxY)
{
	FILE* fp = nullptr;

	errno_t err = fopen_s(&fp, path.c_str(), "rb");

	if (err != 0 || !fp) {
		LOG_ERROR("Navmesh", "파일을 찾을 수 없습니다: {}", path);
		return false;
	}

	NavMeshSetHeader header;
	size_t readLen = fread(&header, sizeof(NavMeshSetHeader), 1, fp);
	if (readLen != 1 || header.magic != NAVMESHSET_MAGIC || header.version != NAVMESHSET_VERSION) {
		LOG_ERROR("Navmesh", "손상된 파일입니다.");
		fclose(fp);
		return false;
	}

	dtNavMesh* mesh = dtAllocNavMesh();
	if (!mesh || dtStatusFailed(mesh->init(&header.params))) {
		if (mesh) dtFreeNavMesh(mesh);
		fclose(fp);
		return false;
	}

	float dMinX = FLT_MAX, dMinY = FLT_MAX, dMinZ = FLT_MAX;
	float dMaxX = -FLT_MAX, dMaxY = -FLT_MAX, dMaxZ = -FLT_MAX;

	for (int i = 0; i < header.numTiles; ++i) {
		NavMeshTileHeader tileHeader;
		fread(&tileHeader, sizeof(tileHeader), 1, fp);
		if (!tileHeader.tileRef || !tileHeader.dataSize) break;

		unsigned char* data = (unsigned char*)dtAlloc(tileHeader.dataSize, DT_ALLOC_PERM);
		if (!data) break;
		fread(data, tileHeader.dataSize, 1, fp);

		mesh->addTile(data, tileHeader.dataSize, DT_TILE_FREE_DATA, tileHeader.tileRef, 0);

		// 현재 타일의 Bounding Box 갱신
		const dtMeshTile* tile = mesh->getTileByRef(tileHeader.tileRef);
		if (tile && tile->header) {
			if (tile->header->bmin[0] < dMinX) dMinX = tile->header->bmin[0];
			if (tile->header->bmin[1] < dMinY) dMinY = tile->header->bmin[1];
			if (tile->header->bmin[2] < dMinZ) dMinZ = tile->header->bmin[2];

			if (tile->header->bmax[0] > dMaxX) dMaxX = tile->header->bmax[0];
			if (tile->header->bmax[1] > dMaxY) dMaxY = tile->header->bmax[1];
			if (tile->header->bmax[2] > dMaxZ) dMaxZ = tile->header->bmax[2];
		}
	}

	fclose(fp);

	outMesh = shared_ptr<dtNavMesh>(mesh, [](dtNavMesh* m) { dtFreeNavMesh(m); });

	outMinY = dMinX;
	outMaxY = dMaxX;
	outMinX = -dMaxZ;
	outMaxX = -dMinZ;

	LOG_INFO("Navmesh", "로드 성공.");
	return true;
}

void NavmeshManager::UeToDetour(const Protocol::PositionInfo& uePos, float* detourPos)
{
	// 기존 제공해주신 매핑 기준: X->Z, Y->X, Z->Y (Y-up 변환)
	detourPos[0] = uePos.y();
	detourPos[1] = uePos.z();
	detourPos[2] = -uePos.x();
}

void NavmeshManager::DetourToUe(const float* detourPos, Protocol::PositionInfo& uePos)
{
	uePos.set_x(-detourPos[2]);
	uePos.set_y(detourPos[0]);
	uePos.set_z(detourPos[1]);
}

bool NavmeshManager::IsOutOfBounds(const Protocol::PositionInfo& pos)
{
	if (!_navQuery) return true; 

	float detourPos[3];
	UeToDetour(pos, detourPos);

	const float extents[3] = { 200.0f, 400.0f, 200.0f };
	dtPolyRef nearestRef = 0;
	float nearestPt[3];

	_navQuery->findNearestPoly(detourPos, extents, &_filter, &nearestRef, nearestPt);

	return (nearestRef == 0); 
}

bool NavmeshManager::CanMove(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos, float edgeToleranceCm, NavFloor* floor)
{
	if (!_navQuery) return false;

	float dStart[3], dDest[3];
	UeToDetour(startPos, dStart);
	UeToDetour(destPos, dDest);

	const float extents[3] = { 200.0f, START_VERTICAL_EXTENT, 200.0f };
	dtPolyRef startRef = 0;
	float nearestStart[3];

	if (floor != nullptr && floor->poly != 0) {
		startRef = floor->poly;
		UeToDetour(floor->pos, nearestStart);
	}
	else {
		_navQuery->findNearestPoly(dStart, extents, &_filter, &startRef, nearestStart);
	}
	if (!startRef) {
		return false;
	}
	if (CanMoveFrom(startRef, nearestStart, dStart, dDest, edgeToleranceCm, floor)) return true;

	// 벽 모서리의 한 점은 폴리곤 여럿에 함께 닿는다. 그 가운데 하나에서만 보면 정직한 이동도 시작하자마자 막히고, findPath는 최단 길을 보장하지 않아
	// 돌아가는 길도 실제보다 길게 나온다. 그래서 거부하기 전에, 시작한 바닥에서 가까이 이어진 폴리곤들 중 지금 위치에 붙은 것마다 다시 본다.
	// 벽 건너편 폴리곤은 가까이에서 이어지지 않으므로 후보가 되지 않는다.
	constexpr int MAX_NEAR_POLYS = 64;
	dtPolyRef polys[MAX_NEAR_POLYS];
	int polyCount = 0;
	_navQuery->findPolysAroundCircle(startRef, nearestStart, 2.0f * edgeToleranceCm, &_filter, polys, nullptr, nullptr, &polyCount, MAX_NEAR_POLYS);
	float points[MAX_NEAR_POLYS][3];
	float distances[MAX_NEAR_POLYS];
	float closest = FLT_MAX;
	for (int i = 0; i < polyCount; ++i) {
		distances[i] = FLT_MAX;
		if (dtStatusFailed(_navQuery->closestPointOnPoly(polys[i], dStart, points[i], nullptr))) continue;
		distances[i] = dtVdist2D(points[i], dStart);
		closest = min(closest, distances[i]);
	}
	for (int i = 0; i < polyCount; ++i) {
		if (distances[i] <= closest + 1.0f && CanMoveFrom(polys[i], points[i], dStart, dDest, edgeToleranceCm, floor)) return true;
	}
	return false;
}

bool NavmeshManager::CanMoveFrom(dtPolyRef startRef, const float* nearestStart, const float* dStart, const float* dDest, float edgeToleranceCm, NavFloor* floor)
{
	// 통과한 폴리곤 위에서 목표에 가장 가까운 점(목표가 폴리곤 위면 그 자리)을 바닥으로 준다(SV8).
	// 조회가 실패하면 시작점 바닥을 준다(NavQuery와 같은 규칙).
	auto setFloor = [&](dtPolyRef ref, const float* dPos, const float* fallback) {
		if (floor == nullptr) return;
		float closest[3];
		DetourToUe(dtStatusSucceed(_navQuery->closestPointOnPoly(ref, dPos, closest, nullptr)) ? closest : fallback, floor->pos);
		floor->poly = ref;
	};

	// 목표 높이는 클라이언트 값이라 그대로 믿지 않는다(SV8) — 목표 쪽 폴리곤 질의 높이를 시작점 바닥 ± 시작점 세로 탐색 범위(300)로 자른다.
	// 정직한 클라이언트(바닥 + 캡슐 반높이 근처)는 자르기 전과 같아 기존 판정이 그대로이고(시작점 바닥으로 바꾸면 경사·가장자리에서
	// 다른 폴리곤이 골라져 돌아가는 길 판정이 바뀜 — sv8-r1 비교 시험), 50m 위 같은 엉터리 z는 이 범위로 묶인다.
	// raycast는 수평으로만 보고, closestPointOnPoly는 폴리곤 위면 x·z만 본다. 높이를 쓰는 곳은 아래 돌아가는 길의 목표 폴리곤 찾기뿐이다.
	const float dDestFlat[3] = { dDest[0], std::clamp(dDest[1], nearestStart[1] - START_VERTICAL_EXTENT, nearestStart[1] + START_VERTICAL_EXTENT), dDest[2] };

	float t = 0; // 충돌 발생 지점 비율 (0.0 ~ 1.0)
	float hitNormal[3];
	dtPolyRef path[256];
	int pathCount = 0;

	dtStatus status = _navQuery->raycast(startRef, nearestStart, dDest, &_filter, &t, hitNormal, path, &pathCount, 256);

	// 경로가 잘렸으면(DT_BUFFER_TOO_SMALL) 마지막 기록 폴리곤이 도착 폴리곤이 아니므로 직선 통과로 보지 않고 아래 돌아가는 길 규칙으로 넘긴다
	if (dtStatusSucceed(status) && !dtStatusDetail(status, DT_BUFFER_TOO_SMALL) && pathCount > 0) {
		if (t >= 1.0f) { setFloor(path[pathCount - 1], dDestFlat, nearestStart); return true; }

		float hitPos[3];
		dtVlerp(hitPos, nearestStart, dDest, t);

		// 수평 거리로 잰다(Detour는 [1]이 높이). 플레이어 z는 캡슐 중심이라 내비메시 표면보다 약 1m 높아서,
		// 3D 거리로 재면 높이 차이만으로 여유를 다 써 버려 경계에 붙은 이동까지 거부된다(S1에서 발견).
		const float dx = hitPos[0] - dDest[0], dz = hitPos[2] - dDest[2];
		if (dx * dx + dz * dz < edgeToleranceCm * edgeToleranceCm) {
			setFloor(path[pathCount - 1], dDestFlat, nearestStart);
			return true;
		}
	}

	// 직선이 막혔어도, 목표가 걷는 영역에서 허용치 안이고 걷는 영역 위로 돌아가는 길이 직선 이동과 비슷하면 받아들인다(L2e, D-186).
	// 내비메시 경계는 충돌 도형에서 20~55cm 떨어져 있어(깎기 20cm + 격자 + 윤곽 단순화) 장애물에 붙어 미끄러지는 캐릭터(캡슐 반지름 42cm)는
	// 시작점·목표가 모두 경계 살짝 밖일 수 있다. 그때 위 직선 검사는 시작하자마자 막혀 정직한 이동을 거부한다(바위를 끼고 돌 때 끌려감).
	// 벽 뚫기는 여전히 거부된다: 벽 건너편은 돌아가는 길이 직선보다 훨씬 길다.
	const float destExtents[3] = { edgeToleranceCm, 300.0f, edgeToleranceCm };
	dtPolyRef destRef = 0;
	float nearestDest[3];
	_navQuery->findNearestPoly(dDestFlat, destExtents, &_filter, &destRef, nearestDest);
	if (!destRef) return false;

	const float ddx = nearestDest[0] - dDest[0], ddz = nearestDest[2] - dDest[2];
	if (ddx * ddx + ddz * ddz > edgeToleranceCm * edgeToleranceCm) return false;

	dtPolyRef detourPolys[32];
	int detourCount = 0;
	const dtStatus pathStatus = _navQuery->findPath(startRef, destRef, nearestStart, nearestDest, &_filter, detourPolys, &detourCount, 32);
	if (dtStatusFailed(pathStatus) || dtStatusDetail(pathStatus, DT_PARTIAL_RESULT) || detourCount == 0 || detourPolys[detourCount - 1] != destRef)
		return false;

	float corners[16 * 3];
	int cornerCount = 0;
	const dtStatus straightStatus = _navQuery->findStraightPath(nearestStart, nearestDest, detourPolys, detourCount, corners, nullptr, nullptr, &cornerCount, 16);
	if (dtStatusFailed(straightStatus) || dtStatusDetail(straightStatus, DT_BUFFER_TOO_SMALL) || cornerCount < 2)
		return false;

	float detourLen = 0.f;
	for (int i = 1; i < cornerCount; ++i) {
		const float sx = corners[i * 3] - corners[(i - 1) * 3], sz = corners[i * 3 + 2] - corners[(i - 1) * 3 + 2];
		detourLen += sqrtf(sx * sx + sz * sz);
	}
	// 끝점이 정확히 목표(가장 가까운 걷는 점)여야 한다
	const float ex = corners[(cornerCount - 1) * 3] - nearestDest[0], ez = corners[(cornerCount - 1) * 3 + 2] - nearestDest[2];
	if (ex * ex + ez * ez > 1.0f) return false;

	const float mx = dDest[0] - dStart[0], mz = dDest[2] - dStart[2];
	const float moveLen = sqrtf(mx * mx + mz * mz);
	// 여유 = 시작점·목표가 각각 경계 밖으로 나갈 수 있는 거리(허용치)의 합
	if (detourLen > moveLen + 2.0f * edgeToleranceCm) return false;
	if (floor != nullptr) { DetourToUe(nearestDest, floor->pos); floor->poly = destRef; }
	return true;
}

bool NavmeshManager::FindPath(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos, std::vector<Protocol::PositionInfo>& outPath)
{
	if (!_navQuery) return false;

	float dStart[3], dDest[3];
	UeToDetour(startPos, dStart);
	UeToDetour(destPos, dDest);

	const float extents[3] = { 100.0f, 200.0f, 100.0f };
	dtPolyRef startRef, endRef;
	float nearestStart[3], nearestEnd[3];

	_navQuery->findNearestPoly(dStart, extents, &_filter, &startRef, nearestStart);
	_navQuery->findNearestPoly(dDest, extents, &_filter, &endRef, nearestEnd);

	if (!startRef || !endRef) return false;

	dtPolyRef pathPolys[256];
	int pathCount = 0;
	_navQuery->findPath(startRef, endRef, nearestStart, nearestEnd, &_filter, pathPolys, &pathCount, 256);

	if (pathCount > 0) {
		float straightPath[256 * 3];
		int straightPathCount = 0;

		_navQuery->findStraightPath(nearestStart, nearestEnd, pathPolys, pathCount,
			straightPath, nullptr, nullptr, &straightPathCount, 256);

		for (int i = 0; i < straightPathCount; ++i) {
			Protocol::PositionInfo point;
			DetourToUe(&straightPath[i * 3], point);
			outPath.push_back(point);
		}
		return true;
	}
	return false;
}

bool NavmeshManager::RayCast(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos)
{
	if (!_navQuery) return false;

	float dStart[3], dDest[3];
	UeToDetour(startPos, dStart);
	UeToDetour(destPos, dDest);

	const float extents[3] = { 50.0f, 100.0f, 50.0f };
	dtPolyRef startRef = 0;
	float nearestStart[3];

	_navQuery->findNearestPoly(dStart, extents, &_filter, &startRef, nearestStart);

	if (!startRef) {
		return false;
	}

	float t = 0;
	float hitNormal[3];
	dtPolyRef path[256];
	int pathCount = 0;

	dtStatus status = _navQuery->raycast(startRef, nearestStart, dDest, &_filter, &t, hitNormal, path, &pathCount, 256);

	if (dtStatusSucceed(status)) {
		if (t >= 0.95f) {
			return true;
		}
	}

	// 벽에 막힘
	return false;
}

bool NavmeshManager::HasClearLine(const Protocol::PositionInfo& a, const Protocol::PositionInfo& b)
{
	if (!_navQuery) return false;

	constexpr float GRAZE_WIDTH_CM = 20.f;   // 내비메시 한 칸(NavGenerator의 cs). 이만큼은 모서리를 스친 것으로 본다
	const float extents[3] = { 50.0f, 100.0f, 50.0f };
	float dA[3], dB[3], floorA[3], floorB[3];
	UeToDetour(a, dA);
	UeToDetour(b, dB);
	dtPolyRef refA = 0, refB = 0;
	_navQuery->findNearestPoly(dA, extents, &_filter, &refA, floorA);
	_navQuery->findNearestPoly(dB, extents, &_filter, &refB, floorB);
	if (!refA || !refB) return false;

	float t = 0;
	float hitNormal[3];
	dtPolyRef polys[256];
	int polyCount = 0;
	if (dtStatusSucceed(_navQuery->raycast(refA, floorA, floorB, &_filter, &t, hitNormal, polys, &polyCount, 256)) && t >= 1.f) return true;

	// 광선이 막혔어도 걸어가는 길이 직선에서 거의 벗어나지 않으면 벽이 아니다
	polyCount = 0;
	_navQuery->findPath(refA, refB, floorA, floorB, &_filter, polys, &polyCount, 256);
	if (polyCount == 0 || polys[polyCount - 1] != refB) return false;
	float corners[256 * 3];
	int cornerCount = 0;
	_navQuery->findStraightPath(floorA, floorB, polys, polyCount, corners, nullptr, nullptr, &cornerCount, 256);
	for (int i = 0; i < cornerCount; ++i)
	{
		float along = 0;
		if (dtDistancePtSegSqr2D(&corners[i * 3], floorA, floorB, along) > GRAZE_WIDTH_CM * GRAZE_WIDTH_CM) return false;
	}
	return cornerCount > 0;
}

void NavmeshManager::FindDashEnd(const Protocol::PositionInfo& startPos, float yawDeg, float rangeCm, float stopBeforeWallCm, Protocol::PositionInfo& outEnd)
{
	outEnd = startPos;
	if (!_navQuery || rangeCm <= 0.f) return;

	const float yawRad = yawDeg * 3.14159265f / 180.f;
	const float dirX = std::cos(yawRad), dirY = std::sin(yawRad);
	Protocol::PositionInfo dest = startPos;
	dest.set_x(startPos.x() + dirX * rangeCm);
	dest.set_y(startPos.y() + dirY * rangeCm);

	float dStart[3], dDest[3];
	UeToDetour(startPos, dStart);
	UeToDetour(dest, dDest);
	const float extents[3] = { 50.0f, 100.0f, 50.0f };
	dtPolyRef startRef = 0;
	float nearestStart[3];
	_navQuery->findNearestPoly(dStart, extents, &_filter, &startRef, nearestStart);
	if (!startRef) return;
	// 가까운 폴리곤을 찾았어도 시작점이 그 위가 아니면(메시 경계 밖) 광선 비율을 시작점에 쓸 수 없다 — 제자리
	const float offX = nearestStart[0] - dStart[0], offZ = nearestStart[2] - dStart[2];
	if (offX * offX + offZ * offZ > 1.f) return;

	float t = 0;
	float hitNormal[3];
	dtPolyRef path[256];
	int pathCount = 0;
	if (!dtStatusSucceed(_navQuery->raycast(startRef, nearestStart, dDest, &_filter, &t, hitNormal, path, &pathCount, 256)) || pathCount <= 0) return;

	// 막히지 않으면 Detour는 t = FLT_MAX를 준다
	const float len = t >= 1.f ? rangeCm : (rangeCm * t - stopBeforeWallCm);
	if (len <= 0.f) return;
	Protocol::PositionInfo end = startPos;
	end.set_x(startPos.x() + dirX * len);
	end.set_y(startPos.y() + dirY * len);
	float dEnd[3];
	UeToDetour(end, dEnd);
	for (int i = pathCount - 1; i >= 0; --i)
	{
		float h = 0.f;
		if (dtStatusSucceed(_navQuery->getPolyHeight(path[i], dEnd, &h)))
		{
			end.set_z(h);
			outEnd = end;
			return;
		}
	}
}

Protocol::PositionInfo NavmeshManager::GetRandomPosition()
{
	Protocol::PositionInfo outPos{};

	if (!_navQuery || !_navMesh) return outPos;

	dtPolyRef randomRef = 0;
	float randomPt[3] = { 0.0f, 0.0f, 0.0f };

	for (int i = 0; i < 10; ++i)
	{
		dtStatus status = _navQuery->findRandomPoint(&_filter, GetRandomFloat, &randomRef, randomPt);

		if (dtStatusSucceed(status) && randomRef != 0)
		{
			unsigned char areaId = 0;
			_navMesh->getPolyArea(randomRef, &areaId);

			DetourToUe(randomPt, outPos);
			return outPos;
		}
	}

	return outPos;
}

bool NavmeshManager::AdjustPositionToNavMesh(Protocol::PositionInfo& pos)
{
	if (!_navQuery) return false;

    float dPos[3];
    UeToDetour(pos, dPos);

    const float extents[3] = { 50.0f, 400.0f, 50.0f }; 
    dtPolyRef nearestRef = 0;
    float nearestPt[3];

    _navQuery->findNearestPoly(dPos, extents, &_filter, &nearestRef, nearestPt);

    if (nearestRef != 0)
    {
        DetourToUe(nearestPt, pos);
        return true;
    }
    return false;
}
