#include "pch.h"

// 서버 전역 서비스(SV2, D-367). 정의를 GameServerLib 안에 두어 단위 시험 exe도 같은 lib을 링크할 수 있게 한다(시험에서는 nullptr 그대로).
// 생성·시작은 GameServer.cpp의 main이 한다. 선언은 pch.h.
shared_ptr<Timer> GTimer = nullptr;
shared_ptr<DatabaseWorker> GDbWorker = nullptr;
unique_ptr<RoomManager> GRoomManager = nullptr;
shared_ptr<AuthLobby> GLobby = nullptr;
shared_ptr<WorldService> GWorld = nullptr;
shared_ptr<AuctionService> GAuction = nullptr;
