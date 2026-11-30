#pragma once
// 서버와 같은 생성 코드(protobuf)를 게임 코드에 들이는 유일한 입구(CC4f, D-324).
// 생성 파일은 UEClient/JM/ThirdParty/JMProtocol/(Common/Protocol/GanPackets.bat이 복사 — 손으로 고치지 않음)에 있고,
// UE가 자동으로 컴파일하지 않는 곳이라 같은 폴더의 JMProtocol_*.cpp가 아래와 같은 보호 안에서 .pb.cc를 컴파일한다.
// 외부 헤더의 경고(UE가 오류로 다루는 C4456·C4668 등)는 THIRD_PARTY_INCLUDES_START/END가 끄므로 protobuf 헤더를 고치지 않는다.
#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
// UE의 check·verify 매크로가 Abseil·protobuf 헤더의 같은 이름과 부딪히지 않게 잠시 치운다
#pragma push_macro("check")
#pragma push_macro("verify")
#undef check
#undef verify
#include "Protocol.pb.h"   // Enum.pb.h·Struct.pb.h도 함께 들어온다
#pragma pop_macro("verify")
#pragma pop_macro("check")
THIRD_PARTY_INCLUDES_END
