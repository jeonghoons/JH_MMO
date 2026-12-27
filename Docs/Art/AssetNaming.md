# 에셋 이름과 폴더

`UEClient/JM/Content` 에셋의 접두와 이름 규칙, 아이콘·애니메이션·이펙트 에셋을 두는 폴더를 다룹니다.

화풍과 외형 기준은 [ArtConcept.md](ArtConcept.md), 외부 에셋의 출처는 [ExternalAssets.md](ExternalAssets.md), VARCO 장비 제작은 [VarcoArmor.md](VarcoArmor.md)에 있습니다. C++ 클래스·파일 이름 규칙은 [Client/CodingStyle.md](../Client/CodingStyle.md), DataTable 애셋과 Row 구조체를 두는 곳은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#데이터-표)에 있습니다.

## 접두

| 종류 | 접두 |
|---|---|
| 블루프린트 | `BP_` |
| 위젯 블루프린트 | `WBP_` — C++ `U<Name>Widget`이면 `WBP_<Name>` |
| 애님 블루프린트 / 애님 레이어 인터페이스 | `ABP_` / `ALI_` |
| 몽타주 / 시퀀스 / 블렌드스페이스 | `AM_` / `AS_` / `BS_` |
| 스켈레탈 메시 / 스태틱 메시 | `SK_` / `SM_` |
| 스켈레탈 메시(UE 템플릿·리타깃 원본) | `SKM_` (`SKM_Manny_Simple`, `SKM_YBot`) |
| 머티리얼 / 인스턴스 | `M_` / `MI_` |
| 텍스처 / 아이콘 | `T_` / `T_Icon_<키>` |
| 데이터 테이블 | `DT_<Table>` — C++ `F<Table>Row`와 짝(`<Table>`은 `AccountTable`처럼 CSV 파일 이름) |
| 파티클 | `P_` |
| 입력 액션 / 매핑 컨텍스트 | `IA_` / `IMC_` |
| Mixamo 원본 애니메이션 | `MX_` |
| UE 템플릿 애니메이션 | `MM_`(남)·`MF_`(여) |
| IK 리그 / 리타기터 / 컨트롤 리그 | `IK_` / `RTG_` / `CR_` |
| 물리 에셋 | `PA_` |
| 랜드스케이프 레이어 정보 / 랜드스케이프 그래스 타입 | `LI_` / `LGT_` |
| 글꼴 / 글꼴 페이스 | `F_` / `FF_` |
| 맵(레벨) | 접두 없음, PascalCase(사용자 결정). 예 `Continent01`, `TestLevel`, `GearGallery` |

- 블루프린트 이름은 C++ 부모 이름과 꼭 같지 않아도 되며(사용자 결정), 이름만 보고 부모 클래스를 알 수 있으면 됩니다(`BP_MyPlayer` → `AJMMyPlayer`, `BP_GameMode` → `AIngameGameModeBase`).
- 외부 팩과 템플릿 원본(`_ThirdParty`·`Paragon*`·`CoreC`·`Character/Mannequin`·`Character/Rampage`)은 원래 이름을 그대로 둡니다.
- VARCO에서 가져온 캐릭터의 재질·텍스처도 가져온 이름을 그대로 둡니다. 제작 도구가 그 이름으로 찾으므로 바꾸면 도구가 찾지 못합니다.

## 애니메이션

- 무기 애셋 이름은 `AS_`·`AM_`·`BS_<무기 애셋명>_<동작>`이고, 공용은 `AM_Common_<동작>`입니다.
- 공격·스킬은 몽타주이고 이름은 `AM_<무기 애셋명>_<동작>`(예: `AM_OneHandSword_Attack`, `AM_Bow_Skill1`), 위치는 `Content/Character/Mannequin/Anims/<무기 애셋명>/`입니다.
- Mixamo 시퀀스는 `MX_<무기 애셋명>_<동작>`으로 이름을 바꾼 뒤 리타깃하면 `AS_<무기 애셋명>_<동작>`이 됩니다.
  - 이름을 바꾸지 않은 `MX_<이름>`(밑줄 없음)은 리타깃 때 팩 이름이 붙어 `AS_<팩>_<이름>`이 됩니다(예: `MX_GreatSwordIdle` → `AS_TwoHandSword_GreatSwordIdle`).

Mixamo 동작의 출처와 다운로드 설정은 [ExternalAssets.md](ExternalAssets.md#애니메이션), 애니메이션 구조는 [Client/Animation.md](../Client/Animation.md)에 있습니다.

## 아이콘

- 장비 아이콘 원본은 512×512 투명 PNG로 저장소 루트 `SourceArt/Icons/`에 두고, 에셋은 `/Game/Equipment/_Icons/T_Icon_<등급번호>_<부위>`로 만듭니다. 무기·방패는 부위 자리에 종류를 씁니다(예: `T_Icon_00_Boots`, `T_Icon_00_OneHandSword`, `T_Icon_00_Shield`).
- 스킬 아이콘은 VARCO 2D 그림이고 에셋은 `Content/UI/Icons/Skill/T_Icon_Skill_<스킬ID>`이며 `SkillTable`의 `Icon` 열로 연결합니다.

아이콘을 찍는 기준은 [ArtConcept.md](ArtConcept.md#아이콘)에 있습니다.

## 이펙트

- 이펙트 이름은 Cascade면 `Content/FX/<분류>/P_<역할>_<이름>`, 나이아가라면 `Content/FX/<분류>/NS_<역할>_<이름>`입니다.
