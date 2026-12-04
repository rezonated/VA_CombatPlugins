// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphJsonCommandlet.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Graph/VA_GraphAsset.h"
#include "Misc/FeedbackContext.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "VA_ComboGraphJson.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboSequencerEditorLog.h"

namespace VA_ComboGraphJsonCommandletPrivate
{
	int32 Export(const FString& ExportPath, const FString& Params)
	{
		FString OutDir;
		if (!FParse::Value(*Params, TEXT("out="), OutDir, false))
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("-export needs -out=<dir>."));
			return 1;
		}
		OutDir = FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), OutDir);

		// An asset's package, or a folder searched with its subfolders
		const FString PackagePath = FPackageName::ObjectPathToPackageName(ExportPath);
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		AssetRegistry.ScanPathsSynchronous({PackagePath, FPackageName::GetLongPackagePath(PackagePath)});
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPackageName(FName(*PackagePath), Assets);
		if (Assets.IsEmpty())
		{
			FARFilter Filter;
			Filter.PackagePaths.Add(FName(*PackagePath));
			Filter.bRecursivePaths = true;
			Filter.ClassPaths.Add(UVA_GraphAsset::StaticClass()->GetClassPathName());
			Filter.bRecursiveClasses = true;
			AssetRegistry.GetAssets(Filter, Assets);
		}
		Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });

		int32 NumExported = 0;
		for (const FAssetData& AssetData : Assets)
		{
			const UVA_GraphAsset* Asset = Cast<UVA_GraphAsset>(AssetData.GetAsset());
			if (!Asset)
			{
				continue;
			}

			const FString Filename = FPaths::Combine(OutDir, Asset->GetName() + TEXT(".json"));
			if (!VA_ComboGraphJson::SaveToFile(*Asset, Filename))
			{
				UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("Could not write %s."), *Filename);
				return 1;
			}
			UE_LOG(LogVA_ComboSequencerEditor, Display, TEXT("Exported %s to %s."), *Asset->GetPathName(), *Filename);
			++NumExported;
		}

		if (NumExported == 0)
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s is no combo graph asset and no folder with one."), *ExportPath);
			return 1;
		}
		UE_LOG(LogVA_ComboSequencerEditor, Display, TEXT("Exported %d combo graphs to %s."), NumExported, *OutDir);
		return 0;
	}

	int32 Import(const FString& ImportFile, const FString& Params)
	{
		FString AssetPath;
		if (!FParse::Value(*Params, TEXT("asset="), AssetPath))
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("-import needs -asset=<package path>."));
			return 1;
		}

		const FString Filename = FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), ImportFile);
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Filename))
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("Could not read %s."), *Filename);
			return 1;
		}

		FVA_ComboGraphJsonImportOptions Options;
		FString RemapText;
		if (FParse::Value(*Params, TEXT("remap="), RemapText, false))
		{
			TArray<FString> Pairs;
			RemapText.ParseIntoArray(Pairs, TEXT(","));
			for (const FString& Pair : Pairs)
			{
				FString From;
				FString To;
				if (!Pair.Split(TEXT("="), &From, &To))
				{
					UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("-remap takes from=to pairs, not %s."), *Pair);
					return 1;
				}
				Options.Remaps.Emplace(From, To);
			}
		}

		const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
		if (!FPackageName::IsValidLongPackageName(PackageName, true))
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s is not a package path."), *AssetPath);
			return 1;
		}

		// The existing asset, or a new one in a new package
		const FString AssetName = FPackageName::GetShortName(PackageName);
		UVA_GraphAsset* Asset = nullptr;
		if (FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName))
		{
			Asset = LoadObject<UVA_GraphAsset>(nullptr, *(PackageName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn);
			if (!Asset)
			{
				UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s exists and is not a combo graph asset."), *PackageName);
				return 1;
			}
		}
		else
		{
			UPackage* Package = CreatePackage(*PackageName);
			Package->MarkAsFullyLoaded();
			Asset = NewObject<UVA_GraphAsset>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Asset);
		}

		FVA_ComboGraphJsonImportReport Report;
		if (!VA_ComboGraphJson::ImportGraph(*Asset, Json, Options, Report))
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s was not imported into %s: %s"), *Filename, *PackageName, *Report.Error.ToString());
			return 1;
		}
		for (const FText& Warning : Report.Warnings)
		{
			UE_LOG(LogVA_ComboSequencerEditor, Warning, TEXT("%s"), *Warning.ToString());
		}
		for (const FVA_GraphIssue& Issue : Report.Issues)
		{
			const FString Line = FString::Printf(
				TEXT("%s: %s: %s"), *PackageName, *VA_GraphValidation::GetNodeLabel(Asset->Nodes, Issue.NodeIndex).ToString(), *Issue.Message.ToString());
			if (Issue.Severity == EVA_GraphIssueSeverity::Error)
			{
				UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s"), *Line);
			}
			else
			{
				UE_LOG(LogVA_ComboSequencerEditor, Warning, TEXT("%s"), *Line);
			}
		}

		// The issues are in the log above, so the save does not report them again
		const FString PackageFilename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		bool bSaved = false;
		FVA_ComboGraphSaveChecks::SaveAnyway([&]() { bSaved = UPackage::SavePackage(Asset->GetPackage(), Asset, *PackageFilename, SaveArgs); });
		if (!bSaved)
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("Could not save %s."), *PackageFilename);
			return 1;
		}

		UE_LOG(LogVA_ComboSequencerEditor, Display, TEXT("Imported %s into %s: %d warnings, %d validation issues."), *Filename, *PackageName,
			Report.Warnings.Num(), Report.Issues.Num());
		return 0;
	}
} // namespace VA_ComboGraphJsonCommandletPrivate

UVA_ComboGraphJsonCommandlet::UVA_ComboGraphJsonCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UVA_ComboGraphJsonCommandlet::Main(const FString& Params)
{
	FString Path;
	if (FParse::Value(*Params, TEXT("export="), Path, false))
	{
		return VA_ComboGraphJsonCommandletPrivate::Export(Path, Params);
	}
	if (FParse::Value(*Params, TEXT("import="), Path, false))
	{
		return VA_ComboGraphJsonCommandletPrivate::Import(Path, Params);
	}

	UE_LOG(LogVA_ComboSequencerEditor, Error,
		TEXT("Usage: -run=VA_ComboGraphJson -export=<asset or folder> -out=<dir>, or -run=VA_ComboGraphJson -import=<file> -asset=<package path> "
			 "[-remap=from=to]"));
	return 1;
}
