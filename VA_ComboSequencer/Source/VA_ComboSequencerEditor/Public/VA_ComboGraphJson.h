// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_GraphValidation.h"

class UVA_GraphAsset;

struct FVA_ComboGraphJsonImportOptions
{
	// Pairs of From and To. Every object and class path that starts with From gets To in its place before it is resolved, pair by pair.
	TArray<TPair<FString, FString>> Remaps;
};

struct FVA_ComboGraphJsonImportReport
{
	// Why the import was refused, empty otherwise. A refused import leaves the asset as it was.
	FText Error;

	// Each starts with the field's path: unknown fields, missing assets and classes, unknown tags and node ids
	TArray<FText> Warnings;

	// The validation of the imported graph, in node order
	TArray<FVA_GraphIssue> Issues;
};

// The text form of a combo graph, JSON with the schema "va-combo-graph". The asset editor, the Content Browser, the VA_ComboGraphJson commandlet
// and the MCP tools share it.
namespace VA_ComboGraphJson
{
	inline constexpr const TCHAR* Schema = TEXT("va-combo-graph");
	inline constexpr int32 Version = 1;

	// The asset as JSON. Fixed keys come first, then every property that differs from its default under its FJsonObjectConverter name, in a
	// fixed order, so the same asset always gives the same text. An open asset editor writes its graph into the asset first.
	VA_COMBOSEQUENCEREDITOR_API FString ExportGraph(const UVA_GraphAsset& Asset);

	// Replaces the asset's settings and graph with Json in one undo transaction, rebuilds an open asset editor, and validates the result.
	// Nodes match the asset's nodes by guid, then by id, and matched nodes keep their guid. Returns false when the import is refused.
	VA_COMBOSEQUENCEREDITOR_API bool ImportGraph(
		UVA_GraphAsset& Asset, const FString& Json, const FVA_ComboGraphJsonImportOptions& Options, FVA_ComboGraphJsonImportReport& OutReport);

	// The node ids ExportGraph writes, parallel to Asset.Nodes. Empty for the Start node and for nodes of an unknown type.
	VA_COMBOSEQUENCEREDITOR_API TArray<FString> MakeNodeIds(const UVA_GraphAsset& Asset);

	// ExportGraph into a UTF-8 file
	VA_COMBOSEQUENCEREDITOR_API bool SaveToFile(const UVA_GraphAsset& Asset, const FString& Filename);

	// ImportGraph, then a Combo Graph message log page with the issues and warnings, and a toast that sums them up
	VA_COMBOSEQUENCEREDITOR_API bool ImportWithReport(UVA_GraphAsset& Asset, const FString& Json, const FVA_ComboGraphJsonImportOptions& Options = {});

	// The JSON entries of the asset editor toolbar and the Content Browser
	VA_COMBOSEQUENCEREDITOR_API void ExportToFilesWithDialog(TConstArrayView<UVA_GraphAsset*> Assets);
	VA_COMBOSEQUENCEREDITOR_API void ImportFromFileWithDialog(UVA_GraphAsset& Asset);
	VA_COMBOSEQUENCEREDITOR_API void CopyToClipboard(const UVA_GraphAsset& Asset);
	VA_COMBOSEQUENCEREDITOR_API bool PasteFromClipboard(UVA_GraphAsset& Asset);
} // namespace VA_ComboGraphJson
