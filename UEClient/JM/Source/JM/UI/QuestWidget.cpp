#include "UI/QuestWidget.h"
#include "UI/UIStyle.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Data/ItemTableRow.h"
#include "Data/MonsterTableRow.h"
#include "Data/QuestTableRow.h"
#include "Managers/JMDataManager.h"
#include "Managers/JMObjectManager.h"
#include "Managers/JMQuestManager.h"
#include "UI/ListRow.h"
#include "UI/WindowFrame.h"

namespace
{
	void SetShown(UWidget* Widget, bool bShown)
	{
		if (Widget) Widget->SetVisibility(bShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	FString ItemName(const UJMDataManager* DataManager, int32 ItemId)
	{
		const FItemTableRow* Item = DataManager ? DataManager->FindItemById(ItemId) : nullptr;
		return Item ? Item->DisplayName.ToString() : FString::Printf(TEXT("아이템 %d"), ItemId);
	}
}

UJMQuestManager* UQuestWidget::GetQuestManager() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UJMQuestManager>() : nullptr;
}

void UQuestWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (BtnAction) BtnAction->OnClicked.AddUniqueDynamic(this, &UQuestWidget::OnActionClicked);
	if (Frame) CloseHandle = Frame->OnCloseClicked.AddUObject(this, &UQuestWidget::OnCloseClicked);
	if (UJMQuestManager* Quest = GetQuestManager())
	{
		QuestChangedHandle = Quest->OnQuestChanged.AddUObject(this, &UQuestWidget::Refresh);
	}
	Refresh();
}

void UQuestWidget::NativeDestruct()
{
	if (UJMQuestManager* Quest = GetQuestManager())
	{
		Quest->OnQuestChanged.Remove(QuestChangedHandle);
	}
	if (Frame) Frame->OnCloseClicked.Remove(CloseHandle);
	Super::NativeDestruct();
}

void UQuestWidget::Refresh()
{
	const UJMQuestManager* Quest = GetQuestManager();
	if (Quest == nullptr || !Quest->IsOpen()) return;
	const UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const bool bAtNpc = Quest->IsAtNpc();

	if (Frame) Frame->SetTitle(FText::FromString(TEXT("퀘스트")));   // 제목은 이름만(U6)

	RowQuestIds = Quest->GetWindowQuestIds();
	SetShown(TxtEmpty, RowQuestIds.Num() == 0);
	if (TxtEmpty) TxtEmpty->SetText(FText::FromString(bAtNpc ? TEXT("이 NPC에게서 받을 퀘스트가 없습니다.") : TEXT("받은 퀘스트가 없습니다.")));

	// 줄은 퀘스트 수만큼만 보인다. 모자라면 만들고 남으면 숨긴다(공통 목록 줄, UI9).
	while (QuestList && RowClass && Rows.Num() < RowQuestIds.Num())
	{
		UListRow* Row = CreateWidget<UListRow>(this, RowClass);
		if (Row == nullptr) break;
		Row->Setup(Rows.Num());
		Row->OnRowClicked.BindUObject(this, &UQuestWidget::OnRowClicked);
		QuestList->AddChild(Row);
		Rows.Add(Row);
	}

	const int32 Selected = Quest->GetSelectedQuestId();
	const FLinearColor TextColor = JMUIStyle::Color(this, JMUIStyle::Token::TextPrimary);
	const FLinearColor ReadyColor = JMUIStyle::Color(this, JMUIStyle::Token::TextHighlight, FLinearColor(1.f, 0.85f, 0.3f));
	const FLinearColor DoneColor = JMUIStyle::Color(this, JMUIStyle::Token::TextMuted, FLinearColor(0.55f, 0.55f, 0.55f));
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		UListRow* Row = Rows[Index];
		if (Row == nullptr) continue;
		if (!RowQuestIds.IsValidIndex(Index))
		{
			Row->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const int32 QuestId = RowQuestIds[Index];
		const FQuestTableRow* QuestRow = DataManager ? DataManager->FindQuest(QuestId) : nullptr;
		const FString Name = QuestRow ? QuestRow->DisplayName : FString::Printf(TEXT("퀘스트 %d"), QuestId);
		const Protocol::QuestState State = Quest->GetState(QuestId);
		const bool bReady = Quest->IsReadyToComplete(QuestId);
		FString Text;
		FLinearColor Color = TextColor;
		if (bReady) { Text = FString::Printf(TEXT("? %s"), *Name); Color = ReadyColor; }
		else if (State == Protocol::QUEST_STATE_NONE) Text = FString::Printf(TEXT("! %s"), *Name);
		else if (State == Protocol::QUEST_STATE_ACTIVE) Text = FString::Printf(TEXT("%s  %d/%d"), *Name, Quest->GetProgress(QuestId), QuestRow ? QuestRow->Count : 0);
		else { Text = FString::Printf(TEXT("%s  완료"), *Name); Color = DoneColor; }
		Row->SetRow(Text, QuestId == Selected, Color);
		Row->SetVisibility(ESlateVisibility::Visible);
	}

	if (TxtDetail) TxtDetail->SetText(FText::FromString(Selected != 0 ? BuildDetailText(Selected) : FString()));

	// [수락]/[완료]: 대화 모드에서만. 받지 않음 = 수락, 진행 중 = 완료(목표를 채웠을 때만 누를 수 있음), 완료함 = 숨김
	const Protocol::QuestState SelectedState = Quest->GetState(Selected);
	const bool bShowAction = bAtNpc && Selected != 0 && SelectedState != Protocol::QUEST_STATE_COMPLETED;
	SetShown(BtnAction, bShowAction);
	if (bShowAction)
	{
		const bool bAccept = SelectedState == Protocol::QUEST_STATE_NONE;
		if (TxtAction) TxtAction->SetText(FText::FromString(bAccept ? TEXT("수락") : TEXT("완료")));
		if (BtnAction) BtnAction->SetIsEnabled(bAccept || Quest->IsReadyToComplete(Selected));
	}
}

FString UQuestWidget::BuildDetailText(int32 QuestId) const
{
	const UJMQuestManager* Quest = GetQuestManager();
	const UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FQuestTableRow* Row = DataManager ? DataManager->FindQuest(QuestId) : nullptr;
	if (Quest == nullptr || Row == nullptr) return FString::Printf(TEXT("퀘스트 %d"), QuestId);

	const Protocol::QuestState State = Quest->GetState(QuestId);

	const FMonsterTableRow* Monster = Row->Kind == EQuestKind::Collect ? nullptr : DataManager->FindMonster(Row->TargetId);
	const FString Goal = Row->Kind == EQuestKind::Collect
		? FString::Printf(TEXT("%s 모으기"), *ItemName(DataManager, Row->TargetId))
		: FString::Printf(TEXT("%s 처치"), Monster ? *Monster->DisplayName : TEXT("몬스터"));
	FString Progress;
	if (State != Protocol::QUEST_STATE_NONE) Progress = FString::Printf(TEXT("  %d / %d"), Quest->GetProgress(QuestId), Row->Count);
	else if (Row->Kind == EQuestKind::Collect) Progress = FString::Printf(TEXT("  %d개"), Row->Count);
	else Progress = FString::Printf(TEXT("  %d마리"), Row->Count);

	// 콜론 나열 대신 소제목 + 줄(U6). 목표를 채웠으면 NPC 앞이 아닐 때만 돌아갈 곳을 알린다
	FString ReturnLine;
	if (Quest->IsReadyToComplete(QuestId) && !Quest->IsAtNpc())
	{
		const UJMObjectManager* ObjectManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
		FString NpcName = ObjectManager ? ObjectManager->FindNpcNameByTemplate(Row->NpcId) : FString();
		if (NpcName.IsEmpty())
		{
			// 의뢰 NPC가 시야 밖이면(사냥터·던전) 액터가 없으므로 NPC 표의 이름을 쓴다
			const FNpcTableRow* NpcRow = DataManager->FindNpc(Row->NpcId);
			NpcName = NpcRow ? NpcRow->DisplayName : FString(TEXT("의뢰한 NPC"));
		}
		ReturnLine = FString::Printf(TEXT("\n%s에게 돌아가세요."), *NpcName);
	}
	FString Reward = FString::Printf(TEXT("경험치 %s\n골드 %s"), *JMUIStyle::GoldText(Row->RewardExp), *JMUIStyle::GoldText(Row->RewardGold));
	if (Row->RewardItemId != 0) Reward += FString::Printf(TEXT("\n%s %d개"), *ItemName(DataManager, Row->RewardItemId), Row->RewardItemCount);

	return FString::Printf(TEXT("%s\n권장 레벨 %d\n\n%s\n\n목표\n%s%s%s\n\n보상\n%s"),
		*Row->DisplayName, Row->RecommendLevel, *Row->Description, *Goal, *Progress, *ReturnLine, *Reward);
}

void UQuestWidget::OnRowClicked(int32 Index)
{
	if (!RowQuestIds.IsValidIndex(Index)) return;
	if (UJMQuestManager* Quest = GetQuestManager()) Quest->SelectQuest(RowQuestIds[Index]);
}

void UQuestWidget::OnActionClicked()
{
	if (UJMQuestManager* Quest = GetQuestManager()) Quest->RequestSelected();
}

void UQuestWidget::OnCloseClicked()
{
	if (UJMQuestManager* Quest = GetQuestManager()) Quest->Close();
}
