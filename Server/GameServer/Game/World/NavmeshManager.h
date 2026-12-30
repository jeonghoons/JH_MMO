#pragma once
#include "pch.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"

struct NavMeshSetHeader {
    int magic;
    int version;
    int numTiles;
    dtNavMeshParams params;
};

struct NavMeshTileHeader {
    dtTileRef tileRef;
    int dataSize;
};

// 걷는 바닥 위의 한 점과 그 점이 놓인 폴리곤. 두께가 거의 없는 벽에서는 한 점이 벽 양쪽 폴리곤에 함께 닿으므로 폴리곤까지 기억해야 같은 쪽에서 이어진다.
struct NavFloor
{
	Protocol::PositionInfo pos;
	dtPolyRef poly = 0;   // 0 = 아직 없음
};

class NavmeshManager
{
public:
	NavmeshManager();
	~NavmeshManager();

	// 같은 path는 한 번만 읽어 Room 간에 공유한다. 쿼리 객체(_navQuery)는 스레드 안전하지 않으므로 인스턴스마다 만든다.
	bool LoadNavMesh(const std::string& path, float& outMinX, float& outMaxX, float& outMinY, float& outMaxY);

	bool IsOutOfBounds(const Protocol::PositionInfo& pos);

	// 시작점에서 목표까지 내비메시 위로 막힘 없이 갈 수 있는가. 목표가 내비메시 경계 밖 edgeToleranceCm(수평 거리) 이내면 허용한다.
	// floor(선택): 앞 이동이 닿은 바닥. 있으면(poly != 0) startPos 대신 거기서 출발하고, 통과하면 이번 이동이 닿은 바닥
	// (시작점에서 이어진 바닥 위에서 목표에 가장 가까운 점, z = 내비메시 바닥 높이)으로 바꾼다. 거부하면 그대로 둔다.
	// 이동마다 startPos에서 바닥을 다시 찾으면 허용치로 벽 안에 들어간 다음 이동이 벽 건너편 바닥에서 출발해 얇은 벽을 나눠 통과한다(Room::PlayerMove).
	// 이어 간 폴리곤에서 읽으므로 층이 겹친 곳에서도 이어진 바닥을 고른다. 직선 통과면 목표 z와 무관하고,
	// 돌아가는 길 규칙은 목표 폴리곤을 목표 z(시작점 바닥 ± 300으로 자름) 근처에서 고른다.
	// 그 바닥에서 막히면 가까이(허용치 × 2) 이어진 바닥 중 startPos에 붙은 곳에서 다시 본다(벽 모서리 점에 선 정직한 이동이 갇히지 않게).
	bool CanMove(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos, float edgeToleranceCm = 100.f, NavFloor* floor = nullptr);

	bool FindPath(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos, std::vector<Protocol::PositionInfo>& outPath);
	
	bool RayCast(const Protocol::PositionInfo& startPos, const Protocol::PositionInfo& destPos);
	// 두 자리 사이에 벽(내비메시가 끊긴 곳)이 없는가. 양끝을 가까운 바닥에 맞춰 광선을 쏘고, 막히면 걸어가는 길이 직선에서 거의 벗어나지 않는지 본다.
	// 플레이어는 벽에 붙으면 내비메시 밖에 설 수 있고, 내비메시 경계선 위에서 쏜 광선은 뚫려 있어도 출발하자마자 막힘으로 나오기 때문이다.
	bool HasClearLine(const Protocol::PositionInfo& a, const Protocol::PositionInfo& b);
	// 보스 돌진 끝점(D-338): 시작점에서 yaw 방향으로 rangeCm까지 내비메시 위로 곧게 가고, 벽에 막히면 그 지점에서 stopBeforeWallCm 앞.
	// 끝점 높이는 광선이 지나간 폴리곤 중 그 점을 품은 것에서 읽는다(층이 겹친 곳에서 다른 층에 내리지 않게).
	// 시작점이 내비메시 위가 아니거나 끝점 높이를 못 찾으면 outEnd = 시작점(제자리)
	void FindDashEnd(const Protocol::PositionInfo& startPos, float yawDeg, float rangeCm, float stopBeforeWallCm, Protocol::PositionInfo& outEnd);

	static float GetRandomFloat()
	{
		return (float)rand() / (float)RAND_MAX;
	}
	Protocol::PositionInfo GetRandomPosition();
	bool AdjustPositionToNavMesh(Protocol::PositionInfo& pos);
private:
	static bool LoadNavMeshFile(const std::string& path, shared_ptr<dtNavMesh>& outMesh, float& outMinX, float& outMaxX, float& outMinY, float& outMaxY);

	static constexpr float START_VERTICAL_EXTENT = 300.f;   // 시작점 바닥을 찾는 세로 범위(위아래)
	// 정해진 바닥 하나에서 출발하는 이동 판정(CanMove가 부름). 좌표는 Detour
	bool CanMoveFrom(dtPolyRef startRef, const float* nearestStart, const float* dStart, const float* dDest, float edgeToleranceCm, NavFloor* floor);

	// 언리얼(Z-up) <-> Detour(Y-up) 좌표 변환 유틸리티
	void UeToDetour(const Protocol::PositionInfo& uePos, float* detourPos);
	void DetourToUe(const float* detourPos, Protocol::PositionInfo& uePos);

private:
	shared_ptr<dtNavMesh> _navMesh;
	dtNavMeshQuery* _navQuery = nullptr;
	dtQueryFilter	_filter;
};

