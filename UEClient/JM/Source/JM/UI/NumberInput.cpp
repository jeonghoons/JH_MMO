#include "UI/NumberInput.h"
#include "Components/EditableTextBox.h"

namespace JMNumberInput
{
	FString DigitsOnly(const FString& Text)
	{
		// 유니코드 문자는 코드 번호로 적는다: 전각 0~9 = FF10~FF19, 전각 빼기 = FF0D, 수학 빼기 = 2212, 전각 마침표 = FF0E
		FString Out;
		bool bMinus = false;
		for (const TCHAR Ch : Text)
		{
			const uint32 Code = static_cast<uint32>(Ch);
			if (Code >= '0' && Code <= '9') Out.AppendChar(Ch);
			else if (Code >= 0xFF10 && Code <= 0xFF19) Out.AppendChar(static_cast<TCHAR>('0' + (Code - 0xFF10)));
			else if (Out.IsEmpty() && (Code == '-' || Code == 0xFF0D || Code == 0x2212)) bMinus = true;
			else if (Code == '.' || Code == 0xFF0E) break;
		}
		return bMinus ? FString() : Out;
	}

	int64 Parse(const FString& Text, int64 MaxValue)
	{
		int64 Value = 0;
		for (const TCHAR Ch : DigitsOnly(Text))
		{
			Value = Value * 10 + (Ch - TEXT('0'));
			if (Value >= MaxValue) return MaxValue;
		}
		return Value;
	}

	void KeepDigits(UEditableTextBox* Box, int64 MaxValue)
	{
		if (Box == nullptr) return;
		const FString Current = Box->GetText().ToString();
		FString Fixed = DigitsOnly(Current);
		if (!Fixed.IsEmpty() && Parse(Fixed, MaxValue) >= MaxValue) Fixed = FString::Printf(TEXT("%lld"), MaxValue);
		if (Fixed != Current) Box->SetText(FText::FromString(Fixed));
	}
}
