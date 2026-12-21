#pragma once
#include "pch.h"

class Room;

// Room 간 이동(DG3b·DG3c, D-216·D-218): 이동 대기·떠나기·들어오기·로딩 대기, 포털·부활, 내보내기, 던전 상태(우두머리·클리어), 시작 지점·더미 배치.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomTransfer
{
public:
	explicit RoomTransfer(Room& room) : _room(room) {}

	// 부활 요청(A2.4, D-149). 죽어 있고 WorldTable.ReviveDelaySec가 지났을 때만 받는다(그 밖은 조용히 버림).
	// 입장 때 배치된 자리로 옮기고 HP를 채운 뒤 SC_REVIVE를 AOI 전체(본인 포함)에 보낸다.
	void PlayerRevive(shared_ptr<Player> player);
	// 포털 사용 요청(L5, D-203). 검증(방 안 → 생존 → 시전·이동 잠금 아님 → 재사용 대기 → 포털 존재 → 도착지 → 거리)을 통과하면
	// 도착지로 옮기고 SC_TELEPORT를 떠나는 자리의 AOI 전체(본인 포함)에 보낸다. 거부는 응답 없이 버린다.
	// 도착지가 다른 구역이면(문 포털) 같은 채널의 그 구역 Room으로 옮긴다(BeginMove — DG3b). 다른 레벨이면 SC_MOVE_RESULT(NOT_AVAILABLE).
	void PlayerUsePortal(shared_ptr<Player> player, int portalId);
	// 포털의 도착지를 정하는 유일한 곳(D-200·D-204). 같은 레벨의 짝 포털 자리(outPos)와 그 마커의 구역(outArea)을 준다.
	PortalRoute ResolvePortalTarget(const struct PortalTriggerPoint& portal, Protocol::PositionInfo& outPos, string& outArea) const;
	// ---- Room 간 이동(DG3b, D-216 — Docs/Server/World.md "Room 이동"). 순서: BeginMove(②) → TryAdvanceMove(③) → WorldService::RequestMove(④)
	//      → OnMoveResolved(⑤ 떠나기, 출발 Room) → PlayerArriveRoom(⑥⑦ 들어오기, 도착 Room) → WorldService::OnPlayerMoved(⑧) ----
	// ⑤ 서비스가 도착 Room을 알려 줬다(없으면 grant.dest가 nullptr). 그 사이 끊김·사망·끝나지 않은 일이 생겼으면 취소하고(잡아 둔 인스턴스 자리는 돌려준다),
	// 아니면 이 방에서 빼고 도착 Room에 넘긴다. 파티장의 던전 입장이면 떠난 뒤 같은 방 파티원의 이동을 시작한다(grant.followers).
	void OnMoveResolved(shared_ptr<Player> player, MoveGrant grant);
	// ⑥ 다른 Room에서 넘어온 플레이어를 받는다: 위치·보정 순번 → SC_ROOM_CHANGE. 레벨이 같으면 바로 FinishArrive(⑦),
	// 다르면 클라이언트가 레벨을 열고 CS_ENTER_ROOM을 보낼 때까지 로딩 대기 목록에 둔다(시야·전투 밖 — DG3c).
	// 인벤토리·로그인 보정은 다시 보내지 않고 쿨타임·포털 재사용 대기는 이어진다.
	void PlayerArriveRoom(shared_ptr<Player> player);
	// 로딩 대기 중인 플레이어가 레벨을 다 열었다(CS_ENTER_ROOM). 대기 목록에 없으면(처음 입장의 중복 요청·같은 레벨 이동) 버린다.
	void PlayerLoadDone(shared_ptr<Player> player);
	// 서버가 이 방의 플레이어를 자기 채널의 마을로 내보낸다(던전 안 파티 탈퇴·자격 없음 — WorldService가 넣는다). 방에 없으면 아무것도 하지 않는다.
	void EjectPlayer(shared_ptr<Player> player);
	// 방 안의 전원을 마을로 내보낸다(클리어 뒤 시간 종료).
	void EjectAll();
	// 우두머리가 죽었다(Monster::OnDead가 같은 Room 잡 안에서 부른다). 남은 우두머리가 없으면 클리어: 전원에게 SC_DUNGEON_STATE, 서비스에 알림.
	void OnBossDead();

	// 대기 중인 플레이어의 끝나지 않은 일이 모두 끝났으면 이동 표시를 켜고 서비스에 도착 Room을 묻는다(③). DB 결과 처리 끝마다 부른다.
	void TryAdvanceMove(const shared_ptr<Player>& player);
	// 1초마다: 대기 시한(MoveWaitTimeoutMs)이 지난 이동을 취소한다(TIMEOUT).
	void UpdateMoves(long long nowMs);
	// 1초마다: 로딩 대기 시한([World] LoadTimeoutSec)을 넘긴 접속을 끊는다.
	void UpdateLoading(long long nowMs);
	// 처음 들어오는 플레이어의 자리(시작 지점, 더미 봇은 [Debug] 규칙)를 정한다.
	void PlaceNewPlayer(const shared_ptr<Player>& player);

	// ---- Room이 입장·퇴장·닫기·틱·몬스터 생성에서 쓰는 상태(CC8 리뷰 ② — friend 대신) ----
	// 로딩 대기 인원. "방에 사람이 없다"를 보는 코드는 _players와 함께 이것도 본다(Room::Close).
	size_t LoadingCount() const { return _loading.size(); }
	// 로딩 대기 중인 접속을 모두 끊는다(Room::Close — 남은 채 닫을 때).
	void ForceCloseLoading();
	// 이 플레이어 객체가 로딩 대기 중이면 목록에서 빼고 true(퇴장 잡 — 같은 id를 다른 객체가 쓸 수 있어 포인터로 비교).
	bool RemoveLoading(const shared_ptr<Player>& player);
	// InitRoom: 이 Room 구역의 PlayerStart 색인을 넣는다.
	void AddStartIndex(int index) { _startIndices.push_back(index); }
	size_t StartCount() const { return _startIndices.size(); }
	// 우두머리 스폰(Room::SpawnMonster)과 InitRoom의 확인
	void OnBossSpawned() { ++_bossAlive; }
	int BossAlive() const { return _bossAlive; }

private:
	Room& _room;
	// ---- Room 간 이동 내부(DG3b) ----
	// ② 이동 요청을 받았다: 확정 전 거래를 취소하고(MOVED) 끝나지 않은 일이 끝나기를 기다린다. destPos가 nullptr이면 도착 Room이 시작 지점을 고른다.
	void BeginMove(const shared_ptr<Player>& player, PlayerMoveReason reason, const MoveRequest& request, const Protocol::PositionInfo* destPos);
	// ⑦ 들어오기를 마친다: _objects·_players 등록 → 본인 SC_ADD_OBJECT → SC_PORTAL_LIST → (부활이면 SC_REVIVE) → (던전이면 SC_DUNGEON_STATE) → 시야 → 서비스에 알림(⑧).
	void FinishArrive(const shared_ptr<Player>& player, PlayerMoveReason reason);
	// 포털 마커 바로 밖(반경 + 0.5~2.5m)의 걷는 자리. 던전 출구로 나온 사람이 입구 포털 앞에 서게 한다. 못 찾으면 마커 자리.
	Protocol::PositionInfo PickPositionNearPortal(const struct PortalTriggerPoint& portal);
	shared_ptr<SendBuffer> MakeDungeonStatePacket() const;
	// 이동을 취소한다(대기·이동 표시 해제). notify가 NONE이 아니면 본인에게 SC_MOVE_RESULT.
	void CancelMove(const shared_ptr<Player>& player, Protocol::MoveResult notify);
	// 이 Room 구역의 시작 지점을 차례대로 하나 골라 그 반경 3m 안의 걷는 자리를 준다(로그인·부활 — 한 자리에 겹쳐 서지 않게, D-216).
	// 구역이 없는 Room(옛 맵)은 첫 PlayerStart 그대로.
	Protocol::PositionInfo PickStartPosition();
	bool PickDummyZonePosition(Protocol::PositionInfo& out);   // DummySpawnZone 안의 내비메시 위치
	// (cx, cy) 반경 r 원 안의 내비메시 위 점(바닥 z). avoidSafe면 안전 구역(이 구역·다른 구역 모두)은 피한다. 30번 시도해 못 찾으면 false
	bool PickNavPointInCircle(float cx, float cy, float r, float zGuess, bool avoidSafe, Protocol::PositionInfo& out);
	// [Debug] DummyRoom=spread(A5.1, D-292): 사냥터 Room은 몬스터 스폰 지점을 차례로 돌며 그 둘레, 마을 Room은 안전 구역 안(시작 지점에서 걸어갈 수 있는 곳)
	bool PickDummySpreadPosition(Protocol::PositionInfo& out);
	void CountDummySpread(size_t index, size_t pointCount);   // 지점별 배치 수를 세고 50명마다 분포 로그
	// 로딩 대기(DG3c): 다른 레벨에서 넘어와 클라이언트가 레벨을 여는 중인 플레이어. _players·_objects·시야에는 아직 없다.
	// 소유 Room은 이미 이 Room이라 끊기면 퇴장 잡이 여기로 온다(PlayerLeaveRoom이 이 목록에서 뺀다).
	struct LoadingEntry
	{
		shared_ptr<Player> player;
		PlayerMoveReason reason = PlayerMoveReason::None;
		long long deadlineMs = 0;
	};
	unordered_map<int, LoadingEntry> _loading;

	// 던전(DG3c): 살아 있는 우두머리 수, 클리어 여부와 시각
	int _bossAlive = 0;
	bool _cleared = false;
	long long _clearedAtMs = 0;

	// 이 Room 구역의 PlayerStart(GameMap::GetPlayerStarts의 색인)와 다음에 고를 차례(DG3b)
	vector<int> _startIndices;
	size_t _nextStart = 0;
	size_t _dummySpreadSeq = 0;   // PickDummySpreadPosition의 차례(방 잡 안에서만 읽고 씀)
	vector<int> _dummySpreadCount;   // 지점(사냥터 = 스폰, 마을 = 안전 구역)별로 배치한 더미 수 — 50명마다 로그로 분포 확인
};
