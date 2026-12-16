#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"

class UUserWidget;

// 공용 UI 스타일(D-270): 글꼴은 UIStyleTable(UJMDataManager)에서 읽는다. 표나 행이 없으면 아무것도 바꾸지 않는다.
namespace JMUIStyle
{
	JM_API extern const FName Body;		// 본문(Pretendard)
	JM_API extern const FName Title;	// 창 제목·이름(Noto Serif KR)

	// 토큰 키(UI9, D-366) — 공통 부품(UWindowFrame·UListRow·UTooltipBox·UTabButton)과 C++로 만드는 글자는 크기·간격·색을 이 키로 읽는다.
	// 값을 바꾸면 UIStyleTable.csv만 고치고 reimport한다(UI10 시안 비교는 값만 갈아끼움).
	namespace Token
	{
		JM_API extern const FName FontSizeTitle;	// FontSize_Title — 창 제목
		JM_API extern const FName FontSizeBody;		// FontSize_Body — 본문(툴팁 본문)
		JM_API extern const FName FontSizeSmall;	// FontSize_Small — 작은 글(툴팁 보조 줄)
		JM_API extern const FName FontSizeRow;		// FontSize_Row — 목록 줄·탭 글자
		JM_API extern const FName PadWindow;		// Pad_Window — 창 틀 안쪽 여백
		JM_API extern const FName TitleBarHeight;	// TitleBarHeight — 제목줄 높이
		JM_API extern const FName RowPadX;			// Row_PadX — 목록 줄 글자 좌우 여백
		JM_API extern const FName RowPadY;			// Row_PadY — 목록 줄 글자 위아래 여백
		JM_API extern const FName TextPrimary;		// Text_Primary — 기본 글자색
		JM_API extern const FName TextMuted;		// Text_Muted — 끝난·흐린 글자색
		JM_API extern const FName TextHighlight;	// Text_Highlight — 강조(완료 가능 퀘스트·내 줄·고른 탭)
		JM_API extern const FName Row;				// Row — 목록 줄 바탕
		JM_API extern const FName RowSelected;		// Row_Selected — 고른 목록 줄 바탕
	}

	// Info의 글꼴 객체·글자체만 Key 스타일의 글꼴로 바꾼다(크기·윤곽선·색은 그대로). 글자체는 같은 이름이 있으면 유지한다.
	JM_API void ApplyFont(const UObject* WorldContext, FSlateFontInfo& Info, FName Key);

	// 표의 색(sRGB → 선형). 행이 없으면 Fallback
	JM_API FLinearColor Color(const UObject* WorldContext, FName Key, const FLinearColor& Fallback = FLinearColor::White);
	// 표의 숫자 토큰(Value 열, UI9). 행이 없으면 Fallback
	JM_API float Value(const UObject* WorldContext, FName Key, float Fallback);
	// Info에 FontKey 글꼴과 SizeKey 크기를 함께 입힌다(크기 행이 없으면 크기는 그대로). C++로 만드는 글자용
	JM_API void ApplyTextStyle(const UObject* WorldContext, FSlateFontInfo& Info, FName FontKey, FName SizeKey);
	// 아이템 등급 테두리 색(행 Grade_<등급 이름> — DESIGN_ART_CONCEPT §2, Epic은 D-270)
	JM_API FLinearColor GradeColor(const UObject* WorldContext, uint8 Grade);
	// 표의 브러시 행(Texture·MarginPx·Color)으로 Out을 채운다. 행·텍스처가 없으면 false(Out은 그대로)
	JM_API bool MakeBrush(const UObject* WorldContext, FName Key, FSlateBrush& Out);

	// 금액·수량 표시: 세 자리마다 쉼표(20,000). 로캘과 무관하게 같은 모양으로 만든다(AU2b, D-281)
	JM_API FString GoldText(int64 Value);

	// 위젯 트리에 공용 스타일을 입힌다(UJMUserWidget이 처음 만들어질 때 부름):
	//   글자(TextBlock·EditableText·EditableTextBox) = 글꼴(이름이 TxtTitle로 시작하면 Title, 나머지 Body)
	//   Border "Panel" = 창 바탕(Window), Border "SlotBg" = 칸 바탕(Slot), Button "Btn*" = 버튼(Button·ButtonHover) (UI3)
	// 트리 안의 다른 사용자 위젯은 각자 자기 트리를 적용한다.
	JM_API void ApplyTree(UUserWidget* Widget);
}
