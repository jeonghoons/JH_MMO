#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"

class UUserWidget;
class UTextBlock;
class UButton;
class UProgressBar;
class UBorder;
class UWidget;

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
		JM_API extern const FName RowSelected;		// Row_Selected — 고른 목록 줄(왼쪽 강조선 색, 바탕은 그 45% — UI11)
		JM_API extern const FName TextShadow;		// Text_Shadow — 창 안 글자 그림자(UI11)
		JM_API extern const FName TextShadowStrong;	// Text_ShadowStrong — 게임 화면 위에 바로 놓인 글자 그림자(HUD·채팅·이름표)
		JM_API extern const FName ShadowOffset;		// ShadowOffset — 그림자 거리(px)
		JM_API extern const FName ButtonPrimaryText;	// ButtonPrimaryText — 주 버튼(밝은 금) 위 글자색
		JM_API extern const FName TextInput;		// Text_Input — 밝은 입력칸(EditableTextBox) 글자색
		JM_API extern const FName TextWarning;		// Text_Warning — 경고 글자(골드 부족 등, U6)
		JM_API extern const FName NamePlayer;		// Name_Player — 다른 플레이어 이름표(UI12, D-379)
		JM_API extern const FName NameParty;		// Name_Party — 파티원 이름표
		JM_API extern const FName NameMonster;		// Name_Monster — 몬스터 이름표
		JM_API extern const FName NameOverlapGapPx;			// Name_OverlapGapPx — 겹쳐서 숨은 이름이 다시 보이는 데 필요한 틈(px)
		JM_API extern const FName NameOverlapSwitchRatio;	// Name_OverlapSwitchRatio — 숨은 이름이 보이는 이름을 밀어내는 데 필요한 거리 차이 비율
		JM_API extern const FName BarTrail;				// Bar_Trail — HP 지연 바 색
		JM_API extern const FName BarTrailHoldSec;		// Bar_TrailHoldSec — HP가 준 뒤 지연 바가 멈춰 있는 시간(초)
		JM_API extern const FName BarTrailDrainPerSec;	// Bar_TrailDrainPerSec — 지연 바가 1초에 줄어드는 비율(1 = 바 전체)
		JM_API extern const FName FontSizeChat;			// FontSize_Chat — 채팅 글자
		JM_API extern const FName ChatNormal;			// Chat_Normal — 채팅 글자색
		JM_API extern const FName ChatSystem;			// Chat_System — 채팅의 시스템 줄 글자색
		JM_API extern const FName ButtonText;			// ButtonText — 보통 버튼·고르지 않은 탭 글자색
		JM_API extern const FName SlotEmpty;			// Slot_Empty — 빈 아이템 칸 테두리 색
		JM_API extern const FName ServerOnline;			// ServerOnline — 로그인 화면 서버 상태 색
		JM_API extern const FName ServerOffline;		// ServerOffline
		JM_API extern const FName ServerConnecting;		// ServerConnecting
		JM_API extern const FName Slot;					// Slot — 아이템 칸 바탕 브러시
		JM_API extern const FName SlotHover;			// SlotHover — 마우스를 올린 아이템 칸 브러시
		JM_API extern const FName KeyCap;				// KeyCap — 단축키 글자 받침 브러시
		JM_API extern const FName FadePanel;			// FadePanel — 게임 화면 위 글자 받침 브러시
	}

	// Info의 글꼴 객체·글자체만 Key 스타일의 글꼴로 바꾼다(크기·윤곽선·색은 그대로). 글자체는 같은 이름이 있으면 유지한다.
	JM_API void ApplyFont(const UObject* WorldContext, FSlateFontInfo& Info, FName Key);

	// 표의 색(sRGB → 선형). 행이 없으면 Fallback
	JM_API FLinearColor Color(const UObject* WorldContext, FName Key, const FLinearColor& Fallback = FLinearColor::White);
	// 표의 숫자 토큰(Value 열, UI9). 행이 없으면 Fallback
	JM_API float Value(const UObject* WorldContext, FName Key, float Fallback);
	// Info에 FontKey 글꼴과 SizeKey 크기를 함께 입힌다(크기 행이 없으면 크기는 그대로). C++로 만드는 글자용
	JM_API void ApplyTextStyle(const UObject* WorldContext, FSlateFontInfo& Info, FName FontKey, FName SizeKey);
	// 아이템 등급 테두리 색(행 Grade_<등급 이름> — Docs/Art/ArtConcept.md "장비 세트", Epic은 D-270)
	JM_API FLinearColor GradeColor(const UObject* WorldContext, uint8 Grade);
	// 표의 브러시 행(Texture·MarginPx·Color)으로 Out을 채운다. 행·텍스처가 없으면 false(Out은 그대로)
	JM_API bool MakeBrush(const UObject* WorldContext, FName Key, FSlateBrush& Out);

	// 금액·수량 표시: 세 자리마다 쉼표(20,000). 로캘과 무관하게 같은 모양으로 만든다(AU2b, D-281)
	JM_API FString GoldText(int64 Value);

	// 글자에 그림자 토큰을 입힌다(bStrong = 게임 화면 위 글자). WBP에서 그림자를 이미 준 글자는 그대로 둔다(UI11)
	JM_API void ApplyShadow(const UObject* WorldContext, UTextBlock* Text, bool bStrong);
	// 버튼에 공용 버튼 틀을 입힌다 — 보통·호버·누름·비활성 4상태, bPrimary면 주 버튼(밝은 금 + 어두운 글자, UI11)
	JM_API void ApplyButtonStyle(const UObject* WorldContext, UButton* Button, bool bPrimary = false);
	// 목록 줄 버튼(UI11): 보통 = Row 색 판, 호버 = 조금 밝게, 고른 줄 = 왼쪽 강조선(RowSelectedBrush × Row_Selected). bClickable이 false면 바탕 없음
	JM_API void ApplyRowStyle(const UObject* WorldContext, UButton* Button, bool bSelected, bool bClickable = true);
	// 밑줄 탭(UI11): 고른 탭 = 금 밑줄(TabSelected) + Text_Highlight 글자, 아닌 탭 = 바탕 없음 + 호버 때 가는 줄(TabHover). Label은 없어도 됨
	JM_API void ApplyTabStyle(const UObject* WorldContext, UButton* Button, UTextBlock* Label, bool bSelected);

	// 상태 바(UI11): 채움 = BarFill(흰 2단 — 바의 FillColorAndOpacity를 곱함), bBackground면 바탕 = BarFrame(틀), 아니면 바탕 없음
	JM_API void StyleBar(const UObject* WorldContext, UProgressBar* Bar, bool bBackground = true);
	// Child를 받침 Border(BrushKey 브러시)로 감싼다 — 같은 부모·같은 자리에 넣고 캔버스·오버레이 칸의 배치를 옮긴다(UI11, WBP를 고치지 않고 받침을 붙일 때).
	// 브러시 행이 없거나 부모가 없으면 감싸지 않고 nullptr
	JM_API UBorder* WrapInBorder(UUserWidget* Owner, UWidget* Child, FName BrushKey, const FMargin& Padding);
	// Old 자리에 New를 넣는다(같은 부모·순서, 캔버스·오버레이·세로/가로 상자 칸 배치와 보이기 상태를 옮김 — 그 밖의 칸은 기본 배치). Old는 부모에서 빠진다 — 쓰는 쪽이 New 안에 다시 넣는다
	JM_API bool ReplaceInParent(UWidget* Old, UWidget* New);

	// 위젯 트리에 공용 스타일을 입힌다(UJMUserWidget이 처음 만들어질 때 부름):
	//   글자(TextBlock·EditableText·EditableTextBox) = 글꼴(이름이 TxtTitle로 시작하면 Title, 나머지 Body) + 그림자(TextBlock만, bStrongShadow면 진하게)
	//   Border "Panel" = 창 바탕(Window), Border "SlotBg" = 칸 바탕(Slot), Button "Btn*" = 버튼(Button·ButtonHover·ButtonPressed·ButtonDisabled),
	//   Button "BtnPrimary*" = 주 버튼(ButtonPrimary·ButtonPrimaryHover) (UI3·UI11)
	// 트리 안의 다른 사용자 위젯은 각자 자기 트리를 적용한다.
	JM_API void ApplyTree(UUserWidget* Widget, bool bStrongShadow = false);
}
