#pragma once
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

// 부하 테스트용 서버 지표(게임 쪽). 세션·패킷 수는 네트워크 계층의 NetStats에 있다. 핫패스에서는 atomic 증가만 하고, 집계/출력은 Metrics::StartReporter 스레드가 한다.
namespace Metrics
{
	// 구간 분위수용 표본 모음. 표본이 적은 지표(Room 틱: 방마다 초당 10개, 시야 인원: 플레이어마다 초당 1개)에만 쓴다.
	// 잠금 한 번 + push_back이라 핫패스(패킷마다)에는 쓰지 않는다.
	struct Percentiles
	{
		long long count = 0;
		double avg = 0, p50 = 0, p95 = 0, p99 = 0, max = 0;
	};

	class SampleStat
	{
	public:
		void Add(long long v)
		{
			std::lock_guard<std::mutex> lock(_mutex);
			_samples.push_back(v);
		}
		// 지금까지 모은 표본으로 분위수를 계산하고 비운다(리포터가 5초마다 호출).
		Percentiles TakeAndReset();

	private:
		std::mutex _mutex;
		std::vector<long long> _samples;
	};

	inline long long NowUs()
	{
		return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	// 아이템 작업(A3.3, RoomItems::StartItemOp → DatabaseWorker::ExecItemOp → RoomItems::OnItemOpDone). 지급·장착·로그인 보정
	inline std::atomic<long long> ItemOpSent{ 0 };       // DB 작업으로 보낸 수(누적)
	inline std::atomic<long long> ItemOpFailed{ 0 };     // 롤백·DB 오류(누적, [Debug] DbItemFailEvery의 강제 롤백 포함)
	inline std::atomic<long long> ItemOpBusy{ 0 };       // 진행 중인 작업이 있어 BUSY로 거부한 요청(누적)
	inline std::atomic<int>       ItemOpInFlight{ 0 };   // 지금 DB에 가 있는 작업 수
	inline SampleStat ItemOpExecUs;    // DB 실행 시간(us)
	inline SampleStat ItemOpTotalUs;   // 요청 → 결과 적용(us, DB 큐 대기 + Room 잡 복귀 포함)
	// 위 둘을 작업 종류별로 나눈 것(ItemOpKind 순서). 5초마다 로그 [itemop] 한 줄로 낸다
	inline constexpr int ITEM_OP_KINDS = 16;
	inline SampleStat ItemOpExecUsByKind[ITEM_OP_KINDS];
	inline SampleStat ItemOpTotalUsByKind[ITEM_OP_KINDS];
	inline SampleStat EquipApplyUs;    // 장착 요청 → 적용(us)

	// 진행 상황 저장(A2.5, RoomSaves::RequestProgressSave → DatabaseWorker::SavePlayerProgress). 값이 달라진 것만 보낸다
	inline std::atomic<long long> ProgressSaveSent{ 0 };       // DB 작업으로 보낸 수(누적)
	inline std::atomic<long long> ProgressSaveCoalesced{ 0 };  // 진행 중인 저장이 있어 합쳐진 요청(누적)
	inline std::atomic<long long> ProgressSaveFailed{ 0 };     // DB 실패(누적)
	inline std::atomic<int>       ProgressSaveInFlight{ 0 };   // 지금 DB에 가 있는 저장 수
	inline SampleStat ProgressSaveExecUs;    // DB 실행 시간(us)
	inline SampleStat ProgressSaveTotalUs;   // 요청 → 완료(us, DB 큐 대기 포함)

	// 중복 접속 차단(A2.7, AuthLobby)
	inline std::atomic<long long> LoginKicks{ 0 };        // 새 로그인 때문에 기존 접속을 끊은(또는 끊긴 접속의 저장을 기다린) 횟수(누적)
	inline std::atomic<long long> LoginBusy{ 0 };         // LOGIN_RESULT_BUSY 응답(대기 시간 초과·더 늦은 로그인에 밀림, 누적)
	inline std::atomic<long long> LoginCloseForced{ 0 };  // 정리 신호가 오지 않아 접속 목록에서 강제로 뺀 횟수(누적, 0이어야 정상)

	// 로그인 처리량(A5.4b). 표본은 us
	inline SampleStat DbJobWaitUs;       // DB 작업 하나가 큐에 들어가 DB 스레드가 꺼내기까지(모든 DB 작업)
	inline SampleStat LoginDbExecUs;     // TryLogin 실행 시간(인증 조회 + 해시 검증 — SV1부터 캐릭터 읽기는 빠짐)
	inline SampleStat LoginLobbyWaitUs;  // 로그인 성공 로비 잡(OnLoginSuccess)이 큐에 들어감 → SC_LOGIN을 보냄(대기 + 처리)
	inline SampleStat LoginTotalUs;      // CS_LOGIN 받음 → SC_LOGIN 보냄(로비가 Send를 부른 시각, 송신 묶기 대기 제외)
	inline std::atomic<int> DbQueueLen{ 0 };   // DB 큐에 쌓인 작업 수(현재)
	inline std::atomic<int> DbJobsRunning{ 0 };   // 지금 실행 중인 DB 작업 수(CC3 종료 대기 — 큐 길이와 함께 0이면 DB가 빔)
	inline std::atomic<int> DbQueueMax{ 0 };   // 구간 최대(리포터가 읽으며 0으로)
	inline std::atomic<long long> DbTryLater{ 0 };   // 줄이 밀려 받지 않은 새 요청 수(누적, ServerConfig MaxQueueWaitMs. 만료 묶음을 미룬 것 포함)

	// 스킬 조준(MC4.2d-1, RoomCombat::PlayerSkillAim). 모두 누적
	inline std::atomic<long long> AimOn{ 0 };         // 켜기 수락
	inline std::atomic<long long> AimReject{ 0 };     // 켜기 거부
	inline std::atomic<long long> AimOff{ 0 };        // 클라 취소로 해제
	inline std::atomic<long long> AimCastClear{ 0 };  // CS_ATTACK으로 해제 (시전 성공·실패 모두)
	inline std::atomic<long long> AimTimeout{ 0 };    // AimMaxMs 초과로 서버가 해제

	// 바닥 드랍(A3.4, RoomDrops::CreateDrop/RemoveDrop)
	inline std::atomic<int>       Drops{ 0 };            // 지금 바닥에 있는 드랍 수(모든 방)
	inline std::atomic<long long> MonsterKills{ 0 };     // 드랍을 굴린 몬스터 처치 수(누적)
	inline std::atomic<long long> DropsCreated{ 0 };     // 만든 드랍 수(누적)
	inline std::atomic<long long> DropsExpired{ 0 };     // DropLifeSec가 지나 지운 수(누적)
	inline std::atomic<long long> DropsEvicted{ 0 };     // MaxDropsPerRoom을 넘어 오래된 것부터 지운 수(누적)
	inline std::atomic<long long> DropsPicked{ 0 };      // 주워서 지운 수(누적, A3.5)
	inline std::atomic<long long> DropsDiscarded{ 0 };   // 플레이어가 버려서 만든 수(누적, DropsCreated에도 들어간다, A3.5)
	inline std::atomic<long long> TradesDone{ 0 };       // 성사된 1:1 거래 수(누적, A4.2)

	// 전역 서비스(DG3a): WorldService가 명부·채널이 바뀔 때 적는다
	inline std::atomic<int>       WorldChannels{ 0 };   // 만들어진 채널 수
	inline std::atomic<int>       WorldRoster{ 0 };     // 접속자 명부 크기(로그인 ~ 정리 완료, 더미 봇 포함)
	inline std::atomic<int>       WorldChannelMax{ 0 }; // 인원이 가장 많은 채널의 인원

	// 파티(DG2): WorldService가 적는다. 앞의 셋은 지금 값, 나머지는 누적
	inline std::atomic<int>       Parties{ 0 };             // 지금 있는 파티 수
	inline std::atomic<int>       PartyMembers{ 0 };        // 파티에 든 사람 수(접속이 모두 끝나면 0이어야 한다)
	inline std::atomic<int>       PartyInvitesPending{ 0 }; // 응답을 기다리는 초대 수
	inline std::atomic<long long> PartyInvites{ 0 };        // 보낸 초대(검증 통과)
	inline std::atomic<long long> PartyAccepted{ 0 };       // 수락해 파티에 들어간 수
	inline std::atomic<long long> PartyDeclined{ 0 };
	inline std::atomic<long long> PartyTimeout{ 0 };        // 응답 시간 초과
	inline std::atomic<long long> PartyRejected{ 0 };       // 초대·수락이 거부된 수(SC_PARTY_RESULT)
	inline std::atomic<long long> PartyCreated{ 0 };
	inline std::atomic<long long> PartyDisbanded{ 0 };      // 한 명만 남아 없어진 파티
	// 경매장(A4.3): AuctionService·Room이 적는다. 앞의 둘은 지금 값, 나머지는 누적
	inline std::atomic<int>       AuctionListings{ 0 };     // 판매 중인 등록 수(서비스의 메모리 목록)
	inline std::atomic<int>       AuctionDbInFlight{ 0 };   // 진행 중인 경매 DB 작업 수 = 혼잡 기준(D-235)이 보는 값. 접속이 모두 끝나면 0이어야 한다
	inline std::atomic<long long> AuctionSearches{ 0 };     // 검색 요청(서비스가 답한 수)
	inline std::atomic<long long> AuctionRegistered{ 0 };
	inline std::atomic<long long> AuctionBought{ 0 };
	inline std::atomic<long long> AuctionCancelled{ 0 };
	inline std::atomic<long long> AuctionClaimed{ 0 };      // 수령한 우편 수
	inline std::atomic<long long> AuctionExpired{ 0 };      // 만료 반환한 등록 수
	inline std::atomic<long long> AuctionRejected{ 0 };     // 거부·실패(SC_AUCTION_RESULT, 성공이 아닌 것 — TRY_LATER 포함)
	inline std::atomic<long long> AuctionTryLater{ 0 };     // 혼잡 기준에 걸려 받지 않은 수(만료 묶음을 미룬 것 포함)
	inline std::atomic<long long> AuctionPartialBuys{ 0 };  // 성공한 구매 중 등록을 다 사지 않은 것(D-281). AuctionBought에도 든다
	inline std::atomic<long long> AuctionConflicts{ 0 };    // 수량 예약에 걸린 거부(NOT_ENOUGH_COUNT·LISTING_BUSY — 같은 등록에 요청이 겹침, D-281)
	// 퀘스트(Q1): Room이 적는다. 수락·완료는 아이템 작업(itemOp 지표에도 든다), 저장은 처치 진행 저장. 마지막 것만 지금 값, 나머지는 누적
	inline std::atomic<long long> QuestAccepted{ 0 };
	inline std::atomic<long long> QuestCompleted{ 0 };
	inline std::atomic<long long> QuestKillCredits{ 0 };    // 처치가 인정돼 진행이 오른 횟수(플레이어·퀘스트마다 1)
	inline std::atomic<long long> QuestRejected{ 0 };       // 거부(SC_QUEST_RESULT — DB 실패는 itemOp fail에 든다)
	inline std::atomic<long long> QuestSaveSent{ 0 };       // 처치 진행 저장을 DB 작업으로 보낸 수
	inline std::atomic<long long> QuestSaveFailed{ 0 };
	inline std::atomic<int>       QuestSaveInFlight{ 0 };   // 지금 DB에 가 있는 처치 진행 저장 수. 접속이 모두 끝나면 0이어야 한다
	inline std::atomic<long long> MailNotices{ 0 };         // 보낸 수령함 알림(SC_MAIL_NOTICE — 판매·만료·로그인, D-262)
	inline std::atomic<int>       Monsters{ 0 };      // 현재 월드에 살아 있거나 시체로 남아 있는 몬스터 수
	inline std::atomic<long long> AttackRequests{ 0 };  // CS_ATTACK 수신 수(누적)
	inline std::atomic<long long> AttackAccepted{ 0 };  // 쿨타임·상태 검사를 통과한 플레이어 공격 수(누적)
	inline std::atomic<long long> AttackRejected{ 0 };  // RoomCombat::CastSkill이 거부해 SC_ATTACK_RESULT를 보낸 수(누적, CP1)
	inline std::atomic<long long> AttackEarlyAccepted{ 0 };  // 허용 오차(AttackEarlyToleranceMs)로 받은 공격 수(누적, D-213)
	inline std::atomic<long long> ZonesCreated{ 0 };   // 생성된 지면 장판 수(누적)
	inline std::atomic<long long> ZoneHits{ 0 };       // 장판이 입힌 피해 횟수(누적)

	// 플레이어 이동 검증 결과(누적, Room::PlayerMove). 보정을 보낸 경우 = Speed + Lock + Nav + Invalid
	inline std::atomic<long long> MoveAccepted{ 0 };
	// 이동 묶음(P2, D-307, 누적): 보낸 SC_MOVE_BATCH 수 · 그 안의 대상 항목 수 · 즉시 방송 앞에서 묶음을 기다리지 않고 따로 보낸 이동 수
	inline std::atomic<long long> MoveBatchPackets{ 0 };
	inline std::atomic<long long> MoveBatchEntries{ 0 };
	inline std::atomic<long long> MoveBatchEarly{ 0 };
	inline std::atomic<long long> MoveRejectSpeed{ 0 };    // 속도 예산 초과
	inline std::atomic<long long> MoveRejectLock{ 0 };     // 이동 잠금(시전) 중 이동
	inline std::atomic<long long> MoveRejectNav{ 0 };      // 내비메시로 갈 수 없는 위치
	inline std::atomic<long long> MoveRejectInvalid{ 0 };  // NaN/Inf
	inline std::atomic<long long> MoveDroppedStale{ 0 };   // 보정 전에 보낸 이동(옛 순번)
	inline std::atomic<long long> MoveSuspects{ 0 };       // 의심 점수가 표시 기준에 닿은 횟수(MoveWatch)
	inline std::atomic<long long> MoveKicks{ 0 };          // 이동 의심 점수로 추방한 수
	inline std::atomic<long long> FloodKicks{ 0 };         // 받는 패킷 수 상한을 넘어 끊은 수(RecvLimiter)
	inline std::atomic<long long> MoveDroppedDead{ 0 };    // 사망 중 이동 (A2.4)
	inline std::atomic<long long> MoveHeightFixed{ 0 };    // 통과한 이동 중 z가 서기 높이 허용치 밖이라 서버가 바로잡은 수(SV8 — 보정은 보내지 않음, 정직한 클라이언트면 0)
	inline std::atomic<long long> MoveHeightDiffMaxCm{ 0 }; // 통과한 이동의 |클라이언트 z - 서기 높이| 최대(구간 최대, 리포터가 읽으며 0으로) — 허용치를 정하는 측정용(SV8)

	// 플레이어 사망·부활(A2.4, RoomTransfer::PlayerRevive). 모두 누적
	inline std::atomic<long long> PlayerDeaths{ 0 };
	inline std::atomic<long long> Revives{ 0 };        // 부활 수락
	inline std::atomic<long long> ReviveReject{ 0 };   // 부활 거부(살아 있음·대기 시간 전)

	// 포털 이동(L5, RoomTransfer::PlayerUsePortal). 모두 누적
	inline std::atomic<long long> PortalUsed{ 0 };     // 이동 수락
	inline std::atomic<long long> PortalReject{ 0 };   // 거부(없는 포털·도착지 없음·거리 밖·사망·시전 중·너무 잦음)

	// Room 간 이동(DG3b, D-216 — RoomTransfer::BeginMove ~ PlayerArriveRoom). 모두 누적
	inline std::atomic<long long> RoomMoveStarted{ 0 };    // 이동 요청을 받아 대기·이동 절차에 들어간 수(포털 + 부활)
	inline std::atomic<long long> RoomMoveDone{ 0 };       // 도착 Room에 들어간 수
	inline std::atomic<long long> RoomMoveRejected{ 0 };   // 갈 수 없는 포털(SC_MOVE_RESULT NOT_AVAILABLE)
	inline std::atomic<long long> RoomMoveTimeout{ 0 };    // 끝나지 않은 일을 기다리다 시간 초과(SC_MOVE_RESULT TIMEOUT)
	inline std::atomic<long long> RoomMoveCanceled{ 0 };   // 대기·이동 중 사망·접속 해제로 취소
	// 아래 셋은 0이어야 정상이다(이동 절차의 구멍을 알리는 값)
	inline std::atomic<long long> RoomMoveAbortBusy{ 0 };  // 떠나기 직전에 끝나지 않은 DB 작업이 남아 있어 취소
	inline std::atomic<long long> DbResultOrphan{ 0 };     // DB 결과가 왔는데 그 플레이어가 (접속은 살아 있는 채) 다른 Room에 있음 → 접속을 끊음
	inline std::atomic<long long> OwnerViolation{ 0 };     // 도착 처리 때 플레이어의 소유 Room이 이 Room이 아님

	// 던전 인스턴스(DG3c — WorldService). 접속이 모두 끝난 뒤 DungeonInstances가 0이 아니면 닫기가 빠진 것이다
	inline std::atomic<int>       DungeonInstances{ 0 };   // 지금 있는 인스턴스 수
	inline std::atomic<long long> DungeonCreated{ 0 };     // 만든 수(누적)
	inline std::atomic<long long> DungeonClosed{ 0 };      // 닫은 수(누적)

	inline SampleStat TickLate;     // Room 틱이 예정보다 늦어진 시간(us) (Timer/JobQueue/IOCP 대기 지연)
	inline SampleStat TickBody;     // Room::Update 본문 처리 시간(us)
	// 틱 끝의 이동 송신(모인 이동이 있는 틱만). TickTotal이 20ms를 넘으면 뒤에 온 공격 요청이 그만큼 기다린다
	inline SampleStat TickMoveBuild;    // 모인 이동을 받는 사람별로 묶는 시간(us)
	inline SampleStat TickMoveHandoff;  // 묶은 세션들을 보내거나 작업 스레드에 넘기는 시간(us)
	inline SampleStat TickTotal;        // 본문 + 묶기 + 넘기기(us)
	inline SampleStat TickMovesSent;    // 한 번에 묶은 대상 수
	// Room 종류별 틱 표본(DG3b — 채널 인원을 마을·사냥터에 나눠 잴 때 어느 쪽이 느린지 본다). [0] = 마을, [1] = 사냥터, [2] = 던전
	inline SampleStat TickLateByKind[3];
	// 틱 지연 분해(A5.4a, D-242): 틱 작업 하나마다 표본 1개. TickLate ≈ 타이머 늦음 + 큐 대기(+ IOCP 배정)
	inline SampleStat TickTimerLate;  // 예정 시각 → 타이머 스레드가 Room 잡 큐에 넣은 시각(us)
	inline SampleStat TickQueueWait;  // 잡 큐에 넣은 시각 → 틱 실행 시작(us) — 앞에 쌓인 작업(이동 패킷 등)을 기다린 시간
	inline SampleStat TickJobsAhead;  // 틱을 넣을 때 그 Room 잡 큐에 이미 쌓여 있던 작업 수
	inline SampleStat TickMoves;      // 직전 틱 이후 그 Room이 처리한 이동 패킷 수(플레이어가 있는 Room만) — 도착 몰림
	inline SampleStat TickBodyByKind[3];
	inline SampleStat SendWakeLate; // 송신 깨우기 작업(Room::OnSendWake)이 예약 시각보다 늦게 돈 시간(us) (P1b — Timer 해상도 + IOCP 대기)
	inline SampleStat ViewPlayers;  // 플레이어 한 명의 시야 안 다른 플레이어 수 (1초마다 플레이어별 표본)
	inline SampleStat ViewObjects;  // 플레이어 한 명의 시야 안 전체 오브젝트 수(플레이어 + 몬스터)

	// AOI 쿼드트리 상태(구간 최대, 방마다 1초에 한 번 Room 잡 안에서 기록, 리포터가 읽으며 0으로)
	inline std::atomic<int> AoiNodes{ 0 };
	inline std::atomic<int> AoiDepth{ 0 };

	// 시야 감사([Debug] ViewAudit, 누적). 플레이어(보는 쪽)와 다른 캐릭터 한 쌍마다 실제 거리로 판정한다.
	inline std::atomic<long long> ViewAuditMust{ 0 };      // 거리 <= R 인 쌍(반드시 보여야 함)
	inline std::atomic<long long> ViewAuditMissing{ 0 };   // 그중 시야 목록에 없는 쌍(누락)
	inline std::atomic<long long> ViewAuditMustNot{ 0 };   // 거리 > R+H 인 쌍(보이면 안 됨)
	inline std::atomic<long long> ViewAuditExtra{ 0 };     // 그중 시야 목록에 있는 쌍(초과)

	// 5초마다 한 줄을 콘솔과 metrics.csv에 기록하는 스레드를 시작한다.
	void StartReporter();
	// 보고 스레드를 멈추고 기다린다(CC3 정상 종료). 멈추기 전에 마지막 구간을 한 줄 더 쓴다.
	void StopReporter();
}
