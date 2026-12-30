#pragma once
#include "pch.h"

class Room;

// 플레이어 저장(진행 상황·액티브 칸)과 DB 결과의 공통 마무리(접속 정리 신호·소유 Room 검사).
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomSaves
{
public:
	explicit RoomSaves(Room& room) : _room(room) {}

	// 액티브 칸 5칸을 DB에 저장한다. DB에 있는 값과 다를 때만 보내고, 진행 중이면 끝난 뒤 최신 값으로 한 번 더 저장한다(순서 보장).
	void RequestQuickSlotSave(shared_ptr<Player> player);
	void OnQuickSlotsSaved(shared_ptr<Player> player, QuickSlotArray saved, bool success);
	// 진행 상황(레벨·경험치·HP)을 DB에 저장한다(A2.5). 골드는 아이템 트랜잭션에서 증감한다(A3.3). DB에 있는 값과 다를 때만 보낸다. 더미 봇은 저장하지 않는다
	// (전원이 dummy 계정 한 행을 쓴다). 주기(UpdateSaves)와 퇴장 때 부르고, 방을 나간 플레이어도 받는다.
	void RequestProgressSave(shared_ptr<Player> player);
	void OnProgressSaved(shared_ptr<Player> player, DB_PlayerProgress saved, ProgressSaveResult result);
	// 방을 나간 플레이어의 저장이 실패했을 때: 잠시 뒤 다시 저장하도록 예약한다. 시한(ServerConfig LeaveSaveRetrySec)이 지났으면 false — 부른 쪽이 잃은 값을 로그에 남긴다.
	bool ScheduleLeaveRetry(const shared_ptr<Player>& player);
	// 예약한 재시도: 아직 저장되지 않은 것을 종류마다 다시 보낸다.
	void RetryLeaveSaves(shared_ptr<Player> player);
	// 1초에 한 번: 주기 저장 시각(ServerConfig Database.PlayerSaveIntervalSec)이 된 플레이어를 저장한다.
	void UpdateSaves(long long nowMs);
	// 중복 접속 차단(A2.7): 끊긴 플레이어가 방에 없고 DB에 가 있는 작업이 0건이면 로비에 알려 접속 목록에서 빼게 한다(플레이어당 한 번).
	// 플레이어가 방을 떠나는 경로와 그 플레이어의 DB 작업 결과를 받는 곳 **모두**에서 불러야 한다 — 빠지면 그 캐릭터는
	// 다음 로그인이 LoginCloseForceSec만큼 막힌다. 새 저장 종류·아이템 작업을 추가하면 여기 조건과 결과 처리 끝에 함께 넣는다.
	void NotifyClosedIfDone(const shared_ptr<Player>& player);
	// DB 결과가 왔는데 그 플레이어가 접속은 살아 있는 채 다른 Room에 있으면(이동 전에 기다리는 절차가 빠진 경로) ERROR를 남기고 접속을 끊는다
	// — 다음 로그인 때 DB 값을 다시 읽는다. 정상이면 일어나지 않는다([metrics] roomMove의 orphan).
	void CheckDbResultOwner(const shared_ptr<Player>& player, const char* what);

private:
	Room& _room;
};
