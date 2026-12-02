#pragma once

#include "CoreMinimal.h"

// 클라이언트 로그 카테고리(CC7, D-328). LogTemp 대신 영역에 맞는 카테고리를 쓴다.
// 콘솔에서 영역별로 끄고 켤 수 있다: 예) "Log LogJMNet Verbose", "Log LogJMCheat off"
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMNet, Log, All);     // Network/: 소켓·세션·패킷 처리
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMData, Log, All);    // DataManager: CSV·DataTable·에셋 로드
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMGame, Log, All);    // Managers/(데이터 제외)·Character/: 오브젝트·인벤토리·거래·파티·퀘스트·경매
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMPlayer, Log, All);  // Player/: 내 캐릭터·시전·시험 폰
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMUI, Log, All);      // UI/: 위젯·UI 매니저
JM_API DECLARE_LOG_CATEGORY_EXTERN(LogJMCheat, Log, All);   // Debug/UJMCheatManager: 개발용 콘솔 명령 출력(출시 빌드에는 없음)
