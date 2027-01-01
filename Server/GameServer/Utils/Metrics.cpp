#include "pch.h"
#include "Utils/Metrics.h"
#include "Network/NetStats.h"
#include "Game/Room/Room.h"
#include <fstream>
#include <filesystem>
#include <thread>

namespace
{
	constexpr int REPORT_INTERVAL_SEC = 5;
	std::mutex GReporterMutex;
	std::condition_variable GReporterCv;
	bool GReporterStop = false;
	std::thread GReporterThread;

	// 정렬된 표본에서 p(0~1) 분위수 (nearest-rank)
	double Rank(const std::vector<long long>& sorted, double p)
	{
		if (sorted.empty()) return 0.0;
		size_t idx = static_cast<size_t>(std::ceil(p * sorted.size()));
		idx = std::clamp<size_t>(idx, 1, sorted.size()) - 1;
		return static_cast<double>(sorted[idx]);
	}

	// 설정 [Paths] SavedDir 아래(지워도 되는 출력, CC4d·D-320). 열 구성이 다른 옛 파일도 같은 폴더에 metrics_old_<run_id>.csv로 남긴다
	std::string CsvPath() { return GServerConfig.savedDir + "/metrics.csv"; }
	constexpr const char* CSV_HEADER =
		"run_id,time,sessions,rooms,players,packets_in_ps,messages_out_ps,tick_late_avg_ms,tick_late_max_ms,tick_body_avg_ms,tick_body_max_ms,"
		"send_calls_ps,bufs_per_send,tick_late_p99_ms,tick_body_p99_ms,sendq_session_max,"
		"send_flush_ps,send_continue_ps,send_direct_ps,flush_gap_p50_ms,flush_gap_p90_ms,flush_gap_p99_ms,"
		"send_wake_ps,send_wake_late_avg_ms,send_wake_late_p99_ms,send_wake_late_max_ms,jobs_ps,job_repost_ps,"
		"job_wait_p50_ms,job_wait_p90_ms,job_wait_p99_ms,job_run_max_ms,flush_run_max_ms,"
		"job_dispatch_p50_ms,job_dispatch_p99_ms,job_busy_ms_ps,flush_busy_ms_ps,flush_runs_ps,send_kick_ps,"
		"session_objects,handles,sendq_total,idle_kicks,sendq_kicks,channels,roster,channel_max,"
		"town_players,field_players,tick_late_p99_town_ms,tick_late_p99_field_ms,tick_body_p99_town_ms,tick_body_p99_field_ms,room_moves,"
		"rooms_alive,monsters,drops,dungeon_players,tick_late_p99_dungeon_ms,tick_body_p99_dungeon_ms,dungeons,dungeons_created,dungeons_closed,"
		"auction_listings,auction_db_inflight,auction_search_ps,auction_try_later,"
		"tick_timer_late_p99_ms,tick_timer_late_max_ms,tick_queue_wait_p50_ms,tick_queue_wait_p99_ms,tick_queue_wait_max_ms,"
		"tick_jobs_ahead_p50,tick_jobs_ahead_p99,tick_jobs_ahead_max,tick_moves_p50,tick_moves_p99,tick_moves_max,"
		"accepts_ps,logins_ps,login_total_p50_ms,login_total_p99_ms,login_total_max_ms,login_db_exec_p50_ms,login_db_exec_p99_ms,"
		"db_wait_p50_ms,db_wait_p99_ms,db_wait_max_ms,db_queue_max,login_lobby_p99_ms,accept_fails,"
		"move_ok,move_reject_speed,move_reject_lock,move_reject_nav,move_reject_invalid,move_suspects,move_kicks,flood_kicks,db_try_later";

	// 누적 카운터의 구간 증가량을 초당 값으로 바꾼다.
	struct RateCounter
	{
		explicit RateCounter(const std::atomic<long long>& src) : _src(src), _prev(src.load()) {}
		double Take()
		{
			const long long now = _src.load();
			const double ps = (now - _prev) / static_cast<double>(REPORT_INTERVAL_SEC);
			_prev = now;
			return ps;
		}
		const std::atomic<long long>& _src;
		long long _prev;
	};

	// ms 분포 칸(NetStats::MsBuckets)의 구간 분위수(ms). 마지막 칸(상한 이상)에 걸리면 상한 값이 나온다.
	struct MsBucketStat
	{
		explicit MsBucketStat(NetStats::MsBuckets& src) : _src(src) {}
		NetStats::MsBuckets& _src;
		long long prev[NetStats::MS_BUCKETS]{};
		double p50 = 0, p90 = 0, p99 = 0;

		void Take()
		{
			long long delta[NetStats::MS_BUCKETS];
			long long total = 0;
			for (int i = 0; i < NetStats::MS_BUCKETS; ++i)
			{
				const long long now = _src[i].load(std::memory_order_relaxed);
				delta[i] = now - prev[i];
				prev[i] = now;
				total += delta[i];
			}
			auto rank = [&](double p) {
				if (total <= 0) return 0.0;
				const long long need = static_cast<long long>(std::ceil(p * total));
				long long acc = 0;
				for (int i = 0; i < NetStats::MS_BUCKETS; ++i)
				{
					acc += delta[i];
					if (acc >= need) return static_cast<double>(i);
				}
				return static_cast<double>(NetStats::MS_BUCKETS - 1);
			};
			p50 = rank(0.50); p90 = rank(0.90); p99 = rank(0.99);
		}
	};

	// 이번 구간에 있었던 아이템 작업을 종류별로 한 줄에 적는다: 이름=건수 실행 평균/p99 전체 평균/p99(ms)
	void ReportItemOpKinds()
	{
		static_assert(static_cast<int>(ItemOpKind::QuestComplete) + 1 == Metrics::ITEM_OP_KINDS, "ItemOpKind를 바꾸면 ITEM_OP_KINDS와 아래 이름도 고친다");
		static constexpr const char* NAMES[Metrics::ITEM_OP_KINDS] = { "Give", "Equip", "LoginFix", "Move", "Pickup", "Discard", "Use", "Trade", "ShopBuy", "ShopSell",
			"AuctionRegister", "AuctionBuy", "AuctionCancel", "MailClaim", "QuestAccept", "QuestComplete" };
		std::string line;
		for (int k = 0; k < Metrics::ITEM_OP_KINDS; ++k)
		{
			const Metrics::Percentiles exec = Metrics::ItemOpExecUsByKind[k].TakeAndReset();
			const Metrics::Percentiles total = Metrics::ItemOpTotalUsByKind[k].TakeAndReset();
			if (exec.count == 0 && total.count == 0) continue;
			line += std::format(" {}={} {:.1f}/{:.1f} {:.1f}/{:.1f}", NAMES[k], exec.count, exec.avg / 1000.0, exec.p99 / 1000.0, total.avg / 1000.0, total.p99 / 1000.0);
		}
		if (!line.empty()) LOG_INFO("itemop", "종류=건수 실행 평균/p99 전체 평균/p99(ms):{}", line);
	}

	// metrics.csv를 이어쓰기로 연다. 헤더는 파일이 없거나 비었을 때만 쓴다(재시작마다 헤더가 다시 들어가던 문제 — P1a).
	// 열 구성이 다른 옛 파일은 이름을 바꿔 남기고 새로 시작한다. 실행은 run_id 열(= 로그 파일의 시작 시각)로 구분한다.
	std::ofstream OpenCsv()
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		bool needHeader = true;
		const std::string CSV_PATH = CsvPath();
		fs::create_directories(GServerConfig.savedDir, ec);
		if (fs::exists(CSV_PATH, ec) && fs::file_size(CSV_PATH, ec) > 0)
		{
			std::string firstLine;
			{
				std::ifstream in(CSV_PATH);
				std::getline(in, firstLine);
			}
			if (!firstLine.empty() && firstLine.back() == '\r') firstLine.pop_back();

			if (firstLine == CSV_HEADER)
			{
				needHeader = false;
			}
			else
			{
				const std::string oldName = std::format("{}/metrics_old_{}.csv", GServerConfig.savedDir, Logger::StartStamp());
				fs::rename(CSV_PATH, oldName, ec);
				if (ec)
					LOG_WARN("metrics", "metrics.csv의 열 구성이 다른데 이름을 바꾸지 못했습니다({}) — 그대로 이어 씁니다", ec.message());
				else
					LOG_INFO("metrics", "metrics.csv의 열 구성이 달라 {}로 옮기고 새로 시작합니다", oldName);
			}
		}

		std::ofstream csv(CSV_PATH, std::ios::app);
		if (needHeader)
			csv << CSV_HEADER << "\n";
		return csv;
	}

	void ReportLoop()
	{
		std::ofstream csv = OpenCsv();
		const std::string runId = Logger::StartStamp();

		long long prevIn = NetStats::PacketsIn.load();
		long long prevOut = NetStats::MessagesOut.load();
		long long prevSendCalls = NetStats::SendCalls.load();
		long long prevSendBufs = NetStats::SendBufs.load();
		long long prevAtkReq = Metrics::AttackRequests.load();
		long long prevAtkOk = Metrics::AttackAccepted.load();
		RateCounter sendFlushes(NetStats::SendFlushes), sendContinues(NetStats::SendContinues), sendDirect(NetStats::SendDirect), sendKicks(NetStats::SendKicks);
		RateCounter sendWakes(NetStats::SendWakes), jobsExecuted(NetStats::JobsExecuted), jobReposts(NetStats::JobReposts);
		RateCounter auctionSearches(Metrics::AuctionSearches);
		RateCounter moveBatchPackets(Metrics::MoveBatchPackets), moveBatchEntries(Metrics::MoveBatchEntries), moveBatchEarly(Metrics::MoveBatchEarly);
		RateCounter accepts(NetStats::Accepts);
		MsBucketStat flushGap(NetStats::FlushGapMs), jobWait(NetStats::JobWaitMs), jobDispatch(NetStats::JobDispatchMs);
		RateCounter jobRunSum(NetStats::JobRunSumUs), flushRunSum(NetStats::FlushRunSumUs), flushRuns(NetStats::FlushRuns);

		for (bool stopNow = false; !stopNow;)
		{
			{
				std::unique_lock<std::mutex> lock(GReporterMutex);
				stopNow = GReporterCv.wait_for(lock, std::chrono::seconds(REPORT_INTERVAL_SEC), [] { return GReporterStop; });
			}
			// 멈춤(StopReporter)이면 이번 구간(5초보다 짧음)을 한 줄 더 쓰고 끝낸다 — 초당 값은 5초로 나눈 값이라 작게 나온다

			long long nowIn = NetStats::PacketsIn.load();
			long long nowOut = NetStats::MessagesOut.load();
			double inPs = (nowIn - prevIn) / static_cast<double>(REPORT_INTERVAL_SEC);
			double outPs = (nowOut - prevOut) / static_cast<double>(REPORT_INTERVAL_SEC);
			prevIn = nowIn;
			prevOut = nowOut;

			// WSASend 호출 수/s와 호출 한 번에 실린 메시지 수(WSABUF 평균) — 송신 묶기(P1b)의 효과 지표
			const long long nowSendCalls = NetStats::SendCalls.load();
			const long long nowSendBufs = NetStats::SendBufs.load();
			const double sendCallsPs = (nowSendCalls - prevSendCalls) / static_cast<double>(REPORT_INTERVAL_SEC);
			const double bufsPerSend = (nowSendCalls > prevSendCalls)
				? (nowSendBufs - prevSendBufs) / static_cast<double>(nowSendCalls - prevSendCalls) : 0.0;
			prevSendCalls = nowSendCalls;
			prevSendBufs = nowSendBufs;

			const long long atkReq = Metrics::AttackRequests.load();
			const long long atkOk = Metrics::AttackAccepted.load();
			const double atkReqPs = (atkReq - prevAtkReq) / static_cast<double>(REPORT_INTERVAL_SEC);
			const double atkOkPs = (atkOk - prevAtkOk) / static_cast<double>(REPORT_INTERVAL_SEC);
			prevAtkReq = atkReq;
			prevAtkOk = atkOk;

			int rooms = 0;
			int players = 0;
			int kindPlayers[3] = { 0, 0, 0 };
			GRoomManager->ForEach([&](const shared_ptr<Room>& room) {
				++rooms;
				players += room->NumPlayers();
				kindPlayers[static_cast<int>(room->GetInfo().kind)] += room->NumPlayers();
			});
			// 살아 있는 Room 객체 수. 닫은 Room이 풀렸으면 rooms(보관소에 있는 수)와 같다(DG3c).
			const int roomsAlive = Room::AliveCount();
			const int worldChannels =Metrics::WorldChannels.load(), worldRoster = Metrics::WorldRoster.load(), worldChannelMax = Metrics::WorldChannelMax.load();

			// 틱 표본은 us 단위 → ms로 출력
			const Metrics::Percentiles late = Metrics::TickLate.TakeAndReset();
			const Metrics::Percentiles body = Metrics::TickBody.TakeAndReset();
			const Metrics::Percentiles moveBuild = Metrics::TickMoveBuild.TakeAndReset();
			const Metrics::Percentiles moveHandoff = Metrics::TickMoveHandoff.TakeAndReset();
			const Metrics::Percentiles tickTotal = Metrics::TickTotal.TakeAndReset();
			const Metrics::Percentiles movesSent = Metrics::TickMovesSent.TakeAndReset();
			Metrics::Percentiles lateKind[3], bodyKind[3];
			for (int k = 0; k < 3; ++k)
			{
				lateKind[k] = Metrics::TickLateByKind[k].TakeAndReset();
				bodyKind[k] = Metrics::TickBodyByKind[k].TakeAndReset();
			}
			// 틱 지연 분해(A5.4a)
			const Metrics::Percentiles tTimer = Metrics::TickTimerLate.TakeAndReset();
			const Metrics::Percentiles tWait = Metrics::TickQueueWait.TakeAndReset();
			const Metrics::Percentiles tAhead = Metrics::TickJobsAhead.TakeAndReset();
			const Metrics::Percentiles tMoves = Metrics::TickMoves.TakeAndReset();
			// 로그인 처리량(A5.4b)
			const double acceptsPs = accepts.Take();
			const Metrics::Percentiles lgTotal = Metrics::LoginTotalUs.TakeAndReset();
			const Metrics::Percentiles lgExec = Metrics::LoginDbExecUs.TakeAndReset();
			const Metrics::Percentiles lgLobby = Metrics::LoginLobbyWaitUs.TakeAndReset();
			const Metrics::Percentiles dbWait = Metrics::DbJobWaitUs.TakeAndReset();
			const int dbQueueMax = Metrics::DbQueueMax.exchange(0);
			const double loginsPs = lgTotal.count / static_cast<double>(REPORT_INTERVAL_SEC);
			const Metrics::Percentiles viewP = Metrics::ViewPlayers.TakeAndReset();
			const Metrics::Percentiles viewO = Metrics::ViewObjects.TakeAndReset();
			const int sendQueueMax = NetStats::SendQueueMax.exchange(0);
			// 연결 정리(A5.0): Sessions는 Disconnect 순간 줄어들므로, 끊긴 세션이 실제로 사라졌는지는 객체 수·프로세스 핸들 수·큐 합계로 본다.
			const int sessionObjs = NetStats::SessionObjects.load();
			DWORD handleCount = 0;
			::GetProcessHandleCount(::GetCurrentProcess(), &handleCount);
			const long long sendQueuedTotal = NetStats::SendQueued.load();
			const long long idleKicks = NetStats::IdleKicks.load();
			const long long sendQueueKicks = NetStats::SendQueueKicks.load();
			const Metrics::Percentiles itExec = Metrics::ItemOpExecUs.TakeAndReset();
			const Metrics::Percentiles itTotal = Metrics::ItemOpTotalUs.TakeAndReset();
			const Metrics::Percentiles eqApply = Metrics::EquipApplyUs.TakeAndReset();
			const Metrics::Percentiles pgExec = Metrics::ProgressSaveExecUs.TakeAndReset();
			const Metrics::Percentiles pgTotal = Metrics::ProgressSaveTotalUs.TakeAndReset();

			// 송신 묶기(P1b) 조사 지표
			const double flushPs = sendFlushes.Take(), continuePs = sendContinues.Take(), directPs = sendDirect.Take(), kickPs = sendKicks.Take();
			const double wakePs = sendWakes.Take(), jobsPs = jobsExecuted.Take(), repostPs = jobReposts.Take();
			flushGap.Take();
			jobWait.Take();
			jobDispatch.Take();
			// 초당 us → 초당 ms(1,000이면 스레드 하나를 꽉 채운 것)
			const double jobBusyMs = jobRunSum.Take() / 1000.0, flushBusyMs = flushRunSum.Take() / 1000.0, flushRunsPs = flushRuns.Take();
			const double jobRunMaxMs = NetStats::JobRunMaxUs.exchange(0) / 1000.0;
			const double flushRunMaxMs = NetStats::FlushRunMaxUs.exchange(0) / 1000.0;
			const Metrics::Percentiles wakeLate = Metrics::SendWakeLate.TakeAndReset();
			const double auctionSearchPs = auctionSearches.Take();
			const double mbPacketsPs = moveBatchPackets.Take(), mbEntriesPs = moveBatchEntries.Take(), mbEarlyPs = moveBatchEarly.Take();

			LOG_INFO("metrics",
				"sessions={} rooms={} players={} monsters={} in/s={:.0f} out/s={:.0f} sendCalls/s={:.0f} bufsPerSend={:.2f} atk(req/ok per s)={:.1f}/{:.1f} zones(total created/hits)={}/{} "
				"move(total ok/speed/lock/nav/bad/stale zfix zdiffMax)={}/{}/{}/{}/{}/{} {} {}cm watch(total suspect/kick/flood)={}/{}/{} "
				"tickLate(avg/p50/p95/p99/max ms)={:.1f}/{:.1f}/{:.1f}/{:.1f}/{:.1f} tickBody(avg/p50/p95/p99/max ms)={:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} "
				"viewPlayers(avg/p99/max)={:.1f}/{:.0f}/{:.0f} viewObjects(avg/p99/max)={:.1f}/{:.0f}/{:.0f} sendQ(total/sessionMax)={}/{} logDrop={} "
				"viewAudit(must/missing mustNot/extra)={}/{} {}/{} aoi(nodes/depth)={}/{} "
				"itemOp(total sent/fail/busy inflight)={}/{}/{} {} itemOpMs(n exec avg/p99/max total avg/p99/max)={} {:.1f}/{:.1f}/{:.1f} {:.1f}/{:.1f}/{:.1f} "
				"equipApplyMs(n avg/p50/p99/max)={} {:.1f}/{:.1f}/{:.1f}/{:.1f} "
				"progressSave(total sent/coalesced/fail inflight)={}/{}/{} {} progressSaveMs(n exec avg/p99/max total avg/p99/max)={} {:.1f}/{:.1f}/{:.1f} {:.1f}/{:.1f}/{:.1f} "
				"aim(total on/reject/off/castClear/timeout)={}/{}/{}/{}/{} atkReject(total sent/earlyOk)={}/{} "
				"revive(total deaths/ok/reject/deadMove)={}/{}/{}/{} portal(total ok/reject)={}/{} "
				"login(total kick/busy/forced)={}/{}/{} "
				"drops(now kills/created/expired/evicted)={} {}/{}/{}/{} pickup(picked/discarded)={}/{} trades={} "
				"sendPath(flush/continue/direct/kick per s)={:.0f}/{:.0f}/{:.0f}/{:.0f} flushGap(p50/p90/p99 ms)={:.0f}/{:.0f}/{:.0f} "
				"sendWake(per s, late avg/p50/p99/max ms)={:.0f} {:.1f}/{:.1f}/{:.1f}/{:.1f} jobs(exec/repost per s)={:.0f}/{:.0f} jobWait(p50/p90/p99 ms)={:.0f}/{:.0f}/{:.0f} jobRunMax={:.1f}ms flushRunMax={:.1f}ms "
				"jobDispatch(p50/p90/p99 ms)={:.0f}/{:.0f}/{:.0f} busy(job/flush ms per s)={:.0f}/{:.0f} flushRuns/s={:.0f} conn(sessionObjs/handles idleKick/sendqKick)={}/{} {}/{} world(channels/roster/chMax)={}/{}/{} "
				"kind(town/field players)={}/{} tickLateP99(town/field ms)={:.1f}/{:.1f} tickBodyP99(town/field ms)={:.2f}/{:.2f} "
				"roomMove(total start/done/reject/timeout/cancel abortBusy/orphan/ownerBad)={}/{}/{}/{}/{} {}/{}/{} "
				"party(now parties/members/invites total invite/accept/decline/timeout/reject created/disbanded)={}/{}/{} {}/{}/{}/{}/{} {}/{} "
				"roomsAlive={} dungeon(now/created/closed players)={}/{}/{} {} tickLateP99(dungeon ms)={:.1f} tickBodyP99(dungeon ms)={:.2f} "
				"auction(now listings/dbInFlight search/s total reg/buy/cancel/claim/expire reject/tryLater partial/conflict)={}/{} {:.1f} {}/{}/{}/{}/{} {}/{} {}/{} "
				"quest(total accept/complete/kill/reject save sent/fail inflight)={}/{}/{}/{} {}/{} {} mailNotice={} "
				"tickSplit(timerLate p99/max ms queueWait p50/p99/max ms ahead p50/p99/max moves p50/p99/max)={:.1f}/{:.1f} {:.1f}/{:.1f}/{:.1f} {:.0f}/{:.0f}/{:.0f} {:.0f}/{:.0f}/{:.0f} "
				"loginRate(accepts/logins per s)={:.0f}/{:.0f} loginMs(total p50/p99/max dbExec p50/p99 lobby p99)={:.1f}/{:.1f}/{:.1f} {:.1f}/{:.1f} {:.1f} "
				"dbWait(p50/p99/max ms queueMax total tryLater)={:.1f}/{:.1f}/{:.1f} {} {} moveBatch(packets/entries/early per s)={:.0f}/{:.0f}/{:.0f} "
				"tickSend(build p50/p99/max handoff p50/p99/max total p50/p99/max ms moves p50/p99/max)={:.2f}/{:.2f}/{:.2f} {:.2f}/{:.2f}/{:.2f} {:.2f}/{:.2f}/{:.2f} {:.0f}/{:.0f}/{:.0f} acceptFails={} monsterIds={}",
				NetStats::Sessions.load(), rooms, players, Metrics::Monsters.load(), inPs, outPs, sendCallsPs, bufsPerSend, atkReqPs, atkOkPs, Metrics::ZonesCreated.load(), Metrics::ZoneHits.load(),
				Metrics::MoveAccepted.load(), Metrics::MoveRejectSpeed.load(), Metrics::MoveRejectLock.load(), Metrics::MoveRejectNav.load(), Metrics::MoveRejectInvalid.load(),
				Metrics::MoveDroppedStale.load(), Metrics::MoveHeightFixed.load(), Metrics::MoveHeightDiffMaxCm.exchange(0),
				Metrics::MoveSuspects.load(), Metrics::MoveKicks.load(), Metrics::FloodKicks.load(),
				late.avg / 1000.0, late.p50 / 1000.0, late.p95 / 1000.0, late.p99 / 1000.0, late.max / 1000.0,
				body.avg / 1000.0, body.p50 / 1000.0, body.p95 / 1000.0, body.p99 / 1000.0, body.max / 1000.0,
				viewP.avg, viewP.p99, viewP.max, viewO.avg, viewO.p99, viewO.max,
				NetStats::SendQueued.load(), sendQueueMax, Logger::Dropped(),
				Metrics::ViewAuditMust.load(), Metrics::ViewAuditMissing.load(), Metrics::ViewAuditMustNot.load(), Metrics::ViewAuditExtra.load(),
				Metrics::AoiNodes.exchange(0), Metrics::AoiDepth.exchange(0),
				Metrics::ItemOpSent.load(), Metrics::ItemOpFailed.load(), Metrics::ItemOpBusy.load(),
				Metrics::ItemOpInFlight.load(), itExec.count,
				itExec.avg / 1000.0, itExec.p99 / 1000.0, itExec.max / 1000.0, itTotal.avg / 1000.0, itTotal.p99 / 1000.0, itTotal.max / 1000.0,
				eqApply.count, eqApply.avg / 1000.0, eqApply.p50 / 1000.0, eqApply.p99 / 1000.0, eqApply.max / 1000.0,
				Metrics::ProgressSaveSent.load(), Metrics::ProgressSaveCoalesced.load(), Metrics::ProgressSaveFailed.load(),
				Metrics::ProgressSaveInFlight.load(), pgExec.count,
				pgExec.avg / 1000.0, pgExec.p99 / 1000.0, pgExec.max / 1000.0, pgTotal.avg / 1000.0, pgTotal.p99 / 1000.0, pgTotal.max / 1000.0,
				Metrics::AimOn.load(), Metrics::AimReject.load(), Metrics::AimOff.load(), Metrics::AimCastClear.load(), Metrics::AimTimeout.load(), Metrics::AttackRejected.load(), Metrics::AttackEarlyAccepted.load(),
				Metrics::PlayerDeaths.load(), Metrics::Revives.load(), Metrics::ReviveReject.load(), Metrics::MoveDroppedDead.load(), Metrics::PortalUsed.load(), Metrics::PortalReject.load(),
				Metrics::LoginKicks.load(), Metrics::LoginBusy.load(), Metrics::LoginCloseForced.load(),
				Metrics::Drops.load(), Metrics::MonsterKills.load(), Metrics::DropsCreated.load(), Metrics::DropsExpired.load(), Metrics::DropsEvicted.load(),
				Metrics::DropsPicked.load(), Metrics::DropsDiscarded.load(), Metrics::TradesDone.load(),
				flushPs, continuePs, directPs, kickPs, flushGap.p50, flushGap.p90, flushGap.p99,
				wakePs, wakeLate.avg / 1000.0, wakeLate.p50 / 1000.0, wakeLate.p99 / 1000.0, wakeLate.max / 1000.0, jobsPs, repostPs,
				jobWait.p50, jobWait.p90, jobWait.p99, jobRunMaxMs, flushRunMaxMs,
				jobDispatch.p50, jobDispatch.p90, jobDispatch.p99, jobBusyMs, flushBusyMs, flushRunsPs,
				sessionObjs, handleCount, idleKicks, sendQueueKicks, worldChannels, worldRoster, worldChannelMax,
				kindPlayers[0], kindPlayers[1], lateKind[0].p99 / 1000.0, lateKind[1].p99 / 1000.0, bodyKind[0].p99 / 1000.0, bodyKind[1].p99 / 1000.0,
				Metrics::RoomMoveStarted.load(), Metrics::RoomMoveDone.load(), Metrics::RoomMoveRejected.load(), Metrics::RoomMoveTimeout.load(), Metrics::RoomMoveCanceled.load(),
				Metrics::RoomMoveAbortBusy.load(), Metrics::DbResultOrphan.load(), Metrics::OwnerViolation.load(),
				Metrics::Parties.load(), Metrics::PartyMembers.load(), Metrics::PartyInvitesPending.load(),
				Metrics::PartyInvites.load(), Metrics::PartyAccepted.load(), Metrics::PartyDeclined.load(), Metrics::PartyTimeout.load(), Metrics::PartyRejected.load(),
				Metrics::PartyCreated.load(), Metrics::PartyDisbanded.load(),
				roomsAlive, Metrics::DungeonInstances.load(), Metrics::DungeonCreated.load(), Metrics::DungeonClosed.load(), kindPlayers[2],
				lateKind[2].p99 / 1000.0, bodyKind[2].p99 / 1000.0,
				Metrics::AuctionListings.load(), Metrics::AuctionDbInFlight.load(), auctionSearchPs,
				Metrics::AuctionRegistered.load(), Metrics::AuctionBought.load(), Metrics::AuctionCancelled.load(), Metrics::AuctionClaimed.load(), Metrics::AuctionExpired.load(),
				Metrics::AuctionRejected.load(), Metrics::AuctionTryLater.load(), Metrics::AuctionPartialBuys.load(), Metrics::AuctionConflicts.load(),
				Metrics::QuestAccepted.load(), Metrics::QuestCompleted.load(), Metrics::QuestKillCredits.load(), Metrics::QuestRejected.load(),
				Metrics::QuestSaveSent.load(), Metrics::QuestSaveFailed.load(), Metrics::QuestSaveInFlight.load(), Metrics::MailNotices.load(),
				tTimer.p99 / 1000.0, tTimer.max / 1000.0, tWait.p50 / 1000.0, tWait.p99 / 1000.0, tWait.max / 1000.0,
				tAhead.p50, tAhead.p99, tAhead.max, tMoves.p50, tMoves.p99, tMoves.max,
				acceptsPs, loginsPs, lgTotal.p50 / 1000.0, lgTotal.p99 / 1000.0, lgTotal.max / 1000.0, lgExec.p50 / 1000.0, lgExec.p99 / 1000.0, lgLobby.p99 / 1000.0,
				dbWait.p50 / 1000.0, dbWait.p99 / 1000.0, dbWait.max / 1000.0, dbQueueMax, Metrics::DbTryLater.load(),
				mbPacketsPs, mbEntriesPs, mbEarlyPs,
				moveBuild.p50 / 1000.0, moveBuild.p99 / 1000.0, moveBuild.max / 1000.0, moveHandoff.p50 / 1000.0, moveHandoff.p99 / 1000.0, moveHandoff.max / 1000.0,
				tickTotal.p50 / 1000.0, tickTotal.p99 / 1000.0, tickTotal.max / 1000.0, movesSent.p50, movesSent.p99, movesSent.max, NetStats::AcceptFails.load(), Room::MonsterIds().InUseCount());

			ReportItemOpKinds();

			auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
			csv << runId << "," << now << "," << NetStats::Sessions.load() << "," << rooms << "," << players << ","
				<< inPs << "," << outPs << "," << late.avg / 1000.0 << "," << late.max / 1000.0 << ","
				<< body.avg / 1000.0 << "," << body.max / 1000.0 << ","
				<< sendCallsPs << "," << bufsPerSend << "," << late.p99 / 1000.0 << "," << body.p99 / 1000.0 << "," << sendQueueMax << ","
				<< flushPs << "," << continuePs << "," << directPs << "," << flushGap.p50 << "," << flushGap.p90 << "," << flushGap.p99 << ","
				<< wakePs << "," << wakeLate.avg / 1000.0 << "," << wakeLate.p99 / 1000.0 << "," << wakeLate.max / 1000.0 << ","
				<< jobsPs << "," << repostPs << ","
				<< jobWait.p50 << "," << jobWait.p90 << "," << jobWait.p99 << "," << jobRunMaxMs << "," << flushRunMaxMs << ","
				<< jobDispatch.p50 << "," << jobDispatch.p99 << "," << jobBusyMs << "," << flushBusyMs << "," << flushRunsPs << "," << kickPs << ","
				<< sessionObjs << "," << handleCount << "," << sendQueuedTotal << "," << idleKicks << "," << sendQueueKicks << "," << worldChannels << "," << worldRoster << "," << worldChannelMax << ","
				<< kindPlayers[0] << "," << kindPlayers[1] << "," << lateKind[0].p99 / 1000.0 << "," << lateKind[1].p99 / 1000.0 << ","
				<< bodyKind[0].p99 / 1000.0 << "," << bodyKind[1].p99 / 1000.0 << "," << Metrics::RoomMoveDone.load() << ","
				<< roomsAlive << "," << Metrics::Monsters.load() << "," << Metrics::Drops.load() << "," << kindPlayers[2] << ","
				<< lateKind[2].p99 / 1000.0 << "," << bodyKind[2].p99 / 1000.0 << ","
				<< Metrics::DungeonInstances.load() << "," << Metrics::DungeonCreated.load() << "," << Metrics::DungeonClosed.load() << ","
				<< Metrics::AuctionListings.load() << "," << Metrics::AuctionDbInFlight.load() << "," << auctionSearchPs << "," << Metrics::AuctionTryLater.load() << ","
				<< tTimer.p99 / 1000.0 << "," << tTimer.max / 1000.0 << "," << tWait.p50 / 1000.0 << "," << tWait.p99 / 1000.0 << "," << tWait.max / 1000.0 << ","
				<< tAhead.p50 << "," << tAhead.p99 << "," << tAhead.max << "," << tMoves.p50 << "," << tMoves.p99 << "," << tMoves.max << ","
				<< acceptsPs << "," << loginsPs << "," << lgTotal.p50 / 1000.0 << "," << lgTotal.p99 / 1000.0 << "," << lgTotal.max / 1000.0 << ","
				<< lgExec.p50 / 1000.0 << "," << lgExec.p99 / 1000.0 << "," << dbWait.p50 / 1000.0 << "," << dbWait.p99 / 1000.0 << "," << dbWait.max / 1000.0 << ","
				<< dbQueueMax << "," << lgLobby.p99 / 1000.0 << "," << NetStats::AcceptFails.load() << ","
				<< Metrics::MoveAccepted.load() << "," << Metrics::MoveRejectSpeed.load() << "," << Metrics::MoveRejectLock.load() << "," << Metrics::MoveRejectNav.load() << "," << Metrics::MoveRejectInvalid.load() << ","
				<< Metrics::MoveSuspects.load() << "," << Metrics::MoveKicks.load() << "," << Metrics::FloodKicks.load() << "," << Metrics::DbTryLater.load() << "\n";
			csv.flush();
		}
	}
}

Metrics::Percentiles Metrics::SampleStat::TakeAndReset()
{
	std::vector<long long> samples;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		samples.swap(_samples);
	}

	Percentiles r;
	if (samples.empty()) return r;
	std::sort(samples.begin(), samples.end());
	long long sum = 0;
	for (long long v : samples) sum += v;
	r.count = static_cast<long long>(samples.size());
	r.avg = sum / static_cast<double>(samples.size());
	r.p50 = Rank(samples, 0.50);
	r.p95 = Rank(samples, 0.95);
	r.p99 = Rank(samples, 0.99);
	r.max = static_cast<double>(samples.back());
	return r;
}

void Metrics::StartReporter()
{
	GReporterThread = std::thread(ReportLoop);
}

void Metrics::StopReporter()
{
	{
		std::lock_guard<std::mutex> lock(GReporterMutex);
		GReporterStop = true;
	}
	GReporterCv.notify_all();
	if (GReporterThread.joinable())
		GReporterThread.join();
}
