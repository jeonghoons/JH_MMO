#pragma once

#include "CoreMinimal.h"

class UEditableTextBox;

// 숫자 입력칸(거래 골드·수량, 상점 수량, 경매 수량·가격)이 함께 쓰는 규칙.
// 숫자만 남기고 쉼표·빈칸·글자는 지운다. 전각 숫자는 반각으로 바꾸고, 소수점 뒤는 버리고, 음수는 빈칸(0)으로 본다("10,000" → 10000).
namespace JMNumberInput
{
	JM_API FString DigitsOnly(const FString& Text);
	// 0 ~ MaxValue. 아주 긴 숫자도 넘치지 않고 MaxValue가 된다
	JM_API int64 Parse(const FString& Text, int64 MaxValue);
	// 칸의 글자를 위 규칙대로 고치고 MaxValue를 넘으면 MaxValue로 덮어쓴다. 빈칸과 0은 입력 중일 수 있어 그대로 둔다.
	// 글자를 고치면 OnTextChanged가 다시 오므로 부르는 쪽이 재진입을 막는다
	JM_API void KeepDigits(UEditableTextBox* Box, int64 MaxValue);
}
