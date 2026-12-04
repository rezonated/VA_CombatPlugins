// Copyright (c) 2026 Vanan Andreas.

#include "SVA_ComboFrameDataTable.h"

#include "Algo/IndexOf.h"
#include "Styling/CoreStyle.h"
#include "VA_ComboEditorSettings.h"
#include "VA_ComboFrameData.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SVA_ComboFrameDataTable"

namespace VA_ComboFrameDataTablePrivate
{
	struct FColumn
	{
		FName Id;
		FText Label;
		float FillWidth = 1.f;
	};

	// Indexed by EVA_ComboFrameDataColumn
	TConstArrayView<FColumn> GetColumns()
	{
		static const FColumn Columns[] = {
			{    TEXT("Name"),     LOCTEXT("NameColumn",   "Node or rule"), 1.6f},
			{ TEXT("Montage"),  LOCTEXT("MontageColumn",        "Montage"), 1.4f},
			{  TEXT("Length"),   LOCTEXT("LengthColumn",         "Length"),  1.f},
			{  TEXT("Active"),   LOCTEXT("ActiveColumn",         "Active"), 1.6f},
			{  TEXT("Window"),   LOCTEXT("WindowColumn",         "Window"), 1.6f},
			{TEXT("BlendOut"), LOCTEXT("BlendOutColumn",      "Blend out"),  1.f},
			{  TEXT("Buffer"),   LOCTEXT("BufferColumn",         "Buffer"),  1.f},
			{   TEXT("Event"),    LOCTEXT("EventColumn",          "Event"),  1.f},
			{   TEXT("Leave"),    LOCTEXT("LeaveColumn", "Earliest leave"),  1.f},
			{    TEXT("Hold"),     LOCTEXT("HoldColumn",           "Hold"),  1.f},
			{   TEXT("Start"),    LOCTEXT("StartColumn",  "Start section"), 1.2f},
			{ TEXT("BlendIn"),  LOCTEXT("BlendInColumn",       "Blend in"),  1.f},
		};
		static_assert(UE_ARRAY_COUNT(Columns) == static_cast<int32>(EVA_ComboFrameDataColumn::Num));
		return Columns;
	}

	FText GetColumnToolTip(EVA_ComboFrameDataColumn Column)
	{
		switch (Column)
		{
			case EVA_ComboFrameDataColumn::Name:
				return LOCTEXT("NameTip", "The combo node, then each rule: its number, its trigger and the node it enters");
			case EVA_ComboFrameDataColumn::Montage:
				return LOCTEXT("MontageTip", "The node's montage, with its play rate when the node Speed times the montage RateScale is not 1");
			case EVA_ComboFrameDataColumn::Length:
				return LOCTEXT("LengthTip", "The play time of the montage sections the node plays, at the play rate");
			case EVA_ComboFrameDataColumn::Active:
				return LOCTEXT("ActiveTip",
					"Each hit window in the played sections, when the attack can hit: the VA Trace Window notify states while VA_ComboSequencerTracer is "
					"enabled. Empty without a plugin that reports hit windows.");
			case EVA_ComboFrameDataColumn::Window:
				return LOCTEXT("WindowTip", "Each transition window in the played sections, from open to close");
			case EVA_ComboFrameDataColumn::BlendOut:
				return LOCTEXT("BlendOutTip", "When the montage starts blending out. A rule that waits for the node end leaves from here.");
			case EVA_ComboFrameDataColumn::Buffer:
				return LOCTEXT("BufferTip", "The node's InputBufferTime: how long a press stays buffered before the window opens or the node ends");
			case EVA_ComboFrameDataColumn::Event:
				return LOCTEXT("EventTip", "When the montage raises the rule's gameplay event");
			case EVA_ComboFrameDataColumn::Leave:
				return LOCTEXT("LeaveTip",
					"The earliest time the rule may leave the node, for a node that starts at its montage start. The server's step timing check uses this "
					"time.");
			case EVA_ComboFrameDataColumn::Hold:
				return LOCTEXT("HoldTip", "How long the input is held for the rule's charge level");
			case EVA_ComboFrameDataColumn::Start:
				return LOCTEXT(
					"StartTip", "The section the rule starts the node it enters at, and the section's time in that node's montage. Empty: the montage start.");
			case EVA_ComboFrameDataColumn::BlendIn:
				return LOCTEXT("BlendInTip",
					"How long the node the rule enters takes to blend in. The node it leaves blends out over the same time. Empty: the montage's own "
					"Blend In.");
			default:
				return FText::GetEmpty();
		}
	}
} // namespace VA_ComboFrameDataTablePrivate

// A table row: node rows in bold, rule rows indented under their node
class SVA_ComboFrameDataTableRow : public SMultiColumnTableRow<TSharedPtr<FVA_ComboFrameDataRow>>
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboFrameDataTableRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable, const TSharedPtr<FVA_ComboFrameDataRow>& InRow)
	{
		Row = InRow;
		FSuperRowType::Construct(FSuperRowType::FArguments(), OwnerTable);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		const int32 ColumnIndex = Algo::IndexOfBy(VA_ComboFrameDataTablePrivate::GetColumns(), ColumnName, &VA_ComboFrameDataTablePrivate::FColumn::Id);
		const EVA_ComboFrameDataColumn Column = static_cast<EVA_ComboFrameDataColumn>(ColumnIndex);
		const bool bNodeRow = Row->RuleIndex == INDEX_NONE;

		// clang-format off
		return SNew(SBox)
		.Padding(FMargin(!bNodeRow && Column == EVA_ComboFrameDataColumn::Name ? 16.f : 4.f, 2.f, 4.f, 2.f))
		[
			SNew(STextBlock)
			.Text(VA_ComboFrameData::GetCellText(*Row, Column, UVA_ComboEditorSettings::Get()->FrameDataRate))
			.Font(FCoreStyle::GetDefaultFontStyle(bNodeRow ? "Bold" : "Regular", 9))
		];
		// clang-format on
	}

private:
	TSharedPtr<FVA_ComboFrameDataRow> Row;
};

void SVA_ComboFrameDataTable::Construct(const FArguments& InArgs)
{
	using namespace VA_ComboFrameDataTablePrivate;

	OnRowClicked = InArgs._OnRowClicked;

	const TSharedRef<SHeaderRow> Header = SNew(SHeaderRow);
	const TConstArrayView<FColumn> Columns = GetColumns();
	for (int32 ColumnIndex = 0; ColumnIndex < Columns.Num(); ++ColumnIndex)
	{
		const FColumn& Column = Columns[ColumnIndex];
		Header->AddColumn(SHeaderRow::Column(Column.Id)
				.DefaultLabel(Column.Label)
				.DefaultTooltip(GetColumnToolTip(static_cast<EVA_ComboFrameDataColumn>(ColumnIndex)))
				.FillWidth(Column.FillWidth));
	}

	// clang-format off
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("RateLabel", "Seconds from the node start, and frames at"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SSegmentedControl<int32>)
				.Value_Lambda([]() { return UVA_ComboEditorSettings::Get()->FrameDataRate; })
				.OnValueChanged_Lambda([](int32 Rate) { UVA_ComboEditorSettings::Get()->SetFrameDataRate(Rate); })
				+ SSegmentedControl<int32>::Slot(30).Text(LOCTEXT("Rate30", "30 fps"))
				+ SSegmentedControl<int32>::Slot(60).Text(LOCTEXT("Rate60", "60 fps"))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SAssignNew(ListView, FRowList)
			.ListItemsSource(&Rows)
			.SelectionMode(ESelectionMode::Single)
			.OnGenerateRow(this, &SVA_ComboFrameDataTable::MakeRowWidget)
			.OnMouseButtonClick(this, &SVA_ComboFrameDataTable::HandleRowClicked)
			.HeaderRow(Header)
		]
	];
	// clang-format on

	// Rows write their frame counts when their widgets are made
	FrameDataRateChangedHandle = UVA_ComboEditorSettings::OnFrameDataRateChanged.AddSP(ListView.ToSharedRef(), &FRowList::RebuildList);
}

SVA_ComboFrameDataTable::~SVA_ComboFrameDataTable()
{
	UVA_ComboEditorSettings::OnFrameDataRateChanged.Remove(FrameDataRateChangedHandle);
}

void SVA_ComboFrameDataTable::SetRows(const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& InRows)
{
	Rows = InRows;
	ListView->RequestListRefresh();
}

TSharedRef<ITableRow> SVA_ComboFrameDataTable::MakeRowWidget(TSharedPtr<FVA_ComboFrameDataRow> Row, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SVA_ComboFrameDataTableRow, OwnerTable, Row);
}

void SVA_ComboFrameDataTable::HandleRowClicked(TSharedPtr<FVA_ComboFrameDataRow> Row)
{
	if (Row)
	{
		OnRowClicked.ExecuteIfBound(*Row);
	}
}

#undef LOCTEXT_NAMESPACE
