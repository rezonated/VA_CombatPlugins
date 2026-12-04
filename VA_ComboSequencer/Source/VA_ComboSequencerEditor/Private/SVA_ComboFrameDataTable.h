// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

struct FVA_ComboFrameDataRow;

// The Frame Data tab's table: a row per combo node and per rule, with times in seconds and in frames at the rate the editor settings hold
class SVA_ComboFrameDataTable : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnRowClicked, const FVA_ComboFrameDataRow& /*Row*/);

	SLATE_BEGIN_ARGS(SVA_ComboFrameDataTable) {}
	SLATE_EVENT(FOnRowClicked, OnRowClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SVA_ComboFrameDataTable() override;

	// Shows a copy of InRows
	void SetRows(const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& InRows);

private:
	using FRowList = SListView<TSharedPtr<FVA_ComboFrameDataRow>>;

	TSharedRef<ITableRow> MakeRowWidget(TSharedPtr<FVA_ComboFrameDataRow> Row, const TSharedRef<STableViewBase>& OwnerTable);
	void HandleRowClicked(TSharedPtr<FVA_ComboFrameDataRow> Row);

	TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows;
	TSharedPtr<FRowList> ListView;
	FOnRowClicked OnRowClicked;
	FDelegateHandle FrameDataRateChangedHandle;
};
