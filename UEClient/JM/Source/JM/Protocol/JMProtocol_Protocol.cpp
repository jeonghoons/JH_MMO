// 생성 코드 Protocol.pb.cc의 컴파일 단위(CC4f, D-324) — 경고·매크로 보호는 JMProtocol.h와 같다. 이 파일만 두고 내용은 늘리지 않는다.
#include "Protocol/JMProtocol.h"

THIRD_PARTY_INCLUDES_START
// UE의 check·verify 매크로가 Abseil·protobuf 헤더의 같은 이름과 부딪히지 않게 잠시 치운다
#pragma push_macro("check")
#pragma push_macro("verify")
#undef check
#undef verify
#include "Protocol.pb.cc"
#pragma pop_macro("verify")
#pragma pop_macro("check")
THIRD_PARTY_INCLUDES_END
