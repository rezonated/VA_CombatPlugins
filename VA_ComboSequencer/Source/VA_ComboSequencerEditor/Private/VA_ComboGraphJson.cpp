// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphJson.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "DesktopPlatformModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EditorDirectories.h"
#include "Framework/Application/SlateApplication.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphEndNodeInfo.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDesktopPlatform.h"
#include "JsonObjectConverter.h"
#include "Logging/MessageLog.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Net/VA_ComboStep.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "VA_ComboGraphJson"

namespace VA_ComboGraphJsonPrivate
{
	using FPropertyFilter = bool (*)(const FProperty&);

	// The auto-layout's columns and gaps, and node sizes at least as large as the graph editor draws them
	constexpr double ColumnStep = 440.0;
	constexpr double LayoutGap = 60.0;

	FVector2D GetLayoutSize(const FVA_GraphNode& Node)
	{
		return Node.NodeType == EVA_GraphNodeType::ComboNode ? FVector2D(236.0, FMath::Max(130.0, 50.0 + 26.0 * Node.NumOutputs)) : FVector2D(160.0, 48.0);
	}

	const TCHAR* GetTypeName(EVA_GraphNodeType NodeType)
	{
		switch (NodeType)
		{
			case EVA_GraphNodeType::ComboNode:
				return TEXT("combo");
			case EVA_GraphNodeType::TransitionNode:
				return TEXT("transition");
			case EVA_GraphNodeType::EndNode:
				return TEXT("end");
			default:
				return nullptr;
		}
	}

	EVA_GraphNodeType ParseType(const FString& TypeName)
	{
		for (const EVA_GraphNodeType NodeType : {EVA_GraphNodeType::ComboNode, EVA_GraphNodeType::TransitionNode, EVA_GraphNodeType::EndNode})
		{
			if (TypeName.Equals(GetTypeName(NodeType), ESearchCase::CaseSensitive))
			{
				return NodeType;
			}
		}
		return EVA_GraphNodeType::Unknown;
	}

	UClass* GetNodeInfoClass(EVA_GraphNodeType NodeType)
	{
		switch (NodeType)
		{
			case EVA_GraphNodeType::ComboNode:
				return UVA_GraphNodeInfo::StaticClass();
			case EVA_GraphNodeType::TransitionNode:
				return UVA_GraphTransitionNodeInfo::StaticClass();
			default:
				return UVA_GraphEndNodeInfo::StaticClass();
		}
	}

	// Properties that are written under fixed keys or not at all
	bool IsSkipped(const FProperty& Property)
	{
		static const TSet<const FProperty*> Skipped = {
			FindFProperty<FProperty>(UVA_GraphAsset::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphAsset, Nodes)),
			FindFProperty<FProperty>(UVA_GraphAsset::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphAsset, OutputTargets)),
			FindFProperty<FProperty>(UVA_GraphAsset::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphAsset, StartNodeIndex)),
			FindFProperty<FProperty>(UVA_GraphNodeInfoBase::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfoBase, NodeName)),
			FindFProperty<FProperty>(UVA_GraphNodeInfoBase::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfoBase, NodeGuid)),
			FindFProperty<FProperty>(UVA_GraphNodeInfo::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfo, Transitions)),
			FindFProperty<FProperty>(UVA_GraphTransitionNodeInfo::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphTransitionNodeInfo, TargetNodeGuid)),
			// The graph editor's pin key, which an import gives a new value
			FindFProperty<FProperty>(FVA_NodeTransitionRule::StaticStruct(), GET_MEMBER_NAME_CHECKED(FVA_NodeTransitionRule, EditorId)),
		};
		return Property.HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated) || Skipped.Contains(&Property);
	}

	bool IsEditorProperty(const FProperty& Property)
	{
		return Property.IsEditorOnlyProperty();
	}

	bool IsRuntimeProperty(const FProperty& Property)
	{
		return !Property.IsEditorOnlyProperty();
	}

	FString GetKey(const FProperty& Property)
	{
		return FJsonObjectConverter::StandardizeCase(Property.GetAuthoredName());
	}

	FString JoinPath(const FString& Path, const FString& Key)
	{
		return Path.IsEmpty() ? Key : Path + TEXT(".") + Key;
	}

	bool IsInstanced(const FObjectPropertyBase& Property)
	{
		return Property.HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)
			|| Property.PropertyClass->HasAnyClassFlags(CLASS_DefaultToInstanced);
	}

	// Structs with a text form go through the converter, the others are written field by field
	bool HasTextForm(const UScriptStruct& Struct)
	{
		const UScriptStruct::ICppStructOps* StructOps = Struct.GetCppStructOps();
		return StructOps && StructOps->HasExportTextItem();
	}

	// The shortest text that reads back as the same value, so 0.1f prints as 0.1
	FString FormatNumber(double Number, bool bFloat)
	{
		if (!FMath::IsFinite(Number))
		{
			// shortcut: JSON has no NaN or infinity, so such a value exports as 0. Upgrade if a property ever needs one.
			return TEXT("0");
		}
		if (FMath::Abs(Number) < 1e15 && Number == FMath::RoundToDouble(Number))
		{
			return FString::Printf(TEXT("%.0f"), Number);
		}
		for (int32 Digits = 1; Digits < 17; ++Digits)
		{
			const FString Text = FString::Printf(TEXT("%.*g"), Digits, Number);
			const double Parsed = FCString::Atod(*Text);
			if (bFloat ? static_cast<float>(Parsed) == static_cast<float>(Number) : Parsed == Number)
			{
				return Text;
			}
		}
		return FString::Printf(TEXT("%.17g"), Number);
	}

	TSharedRef<FJsonValue> MakePosition(const FVector2D& Position)
	{
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(Position.X), MakeShared<FJsonValueNumber>(Position.Y)});
	}

	// snake_case of a node name: "Light 1" gives light_1 and "HeavyAttack" gives heavy_attack
	FString ToSnakeCase(FName Name)
	{
		const FString Text = Name.IsNone() ? FString() : Name.ToString();
		FString Id;
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			const TCHAR Char = Text[Index];
			if (!FChar::IsAlnum(Char))
			{
				if (!Id.IsEmpty() && !Id.EndsWith(TEXT("_")))
				{
					Id += TEXT('_');
				}
				continue;
			}

			// A capital starts a word after a lower case letter or a digit, and before a lower case letter in a run of capitals
			const bool bWordStart = FChar::IsUpper(Char) && Index > 0
								 && (FChar::IsLower(Text[Index - 1]) || FChar::IsDigit(Text[Index - 1])
									 || (FChar::IsUpper(Text[Index - 1]) && Index + 1 < Text.Len() && FChar::IsLower(Text[Index + 1])));
			if (bWordStart && !Id.IsEmpty() && !Id.EndsWith(TEXT("_")))
			{
				Id += TEXT('_');
			}
			Id += FChar::ToLower(Char);
		}
		Id.RemoveFromEnd(TEXT("_"));
		return Id;
	}

	// The id of each node, parallel to Asset.Nodes: the snake_case name, or the type and its count when there is no name, made unique with _2,
	// _3 and so on. Empty for the Start node and for nodes of an unknown type.
	TArray<FString> MakeNodeIds(const UVA_GraphAsset& Asset)
	{
		TArray<FString> Ids;
		Ids.SetNum(Asset.Nodes.Num());
		TSet<FString> UsedIds;
		TMap<EVA_GraphNodeType, int32> TypeCounts;
		for (int32 NodeIndex = 0; NodeIndex < Asset.Nodes.Num(); ++NodeIndex)
		{
			const FVA_GraphNode& Node = Asset.Nodes[NodeIndex];
			const TCHAR* TypeName = GetTypeName(Node.NodeType);
			if (!TypeName)
			{
				continue;
			}

			const int32 TypeCount = ++TypeCounts.FindOrAdd(Node.NodeType);
			FString Base = Node.NodeInfo ? ToSnakeCase(Node.NodeInfo->NodeName) : FString();
			if (Base.IsEmpty())
			{
				Base = FString::Printf(TEXT("%s_%d"), TypeName, TypeCount);
			}

			FString Id = Base;
			for (int32 Suffix = 2; UsedIds.Contains(Id); ++Suffix)
			{
				Id = FString::Printf(TEXT("%s_%d"), *Base, Suffix);
			}
			UsedIds.Add(Id);
			Ids[NodeIndex] = MoveTemp(Id);
		}
		return Ids;
	}

	void WriteProperties(const UStruct& Struct, const void* Data, const void* Defaults, FJsonObject& Out, FPropertyFilter Filter = nullptr);

	TSharedRef<FJsonValue> WriteInstanced(const UObject& Object)
	{
		const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("class"), Object.GetClass()->GetPathName());
		WriteProperties(*Object.GetClass(), &Object, Object.GetClass()->GetDefaultObject(), *Out);
		return MakeShared<FJsonValueObject>(Out);
	}

	// Default is the value's default, or nullptr for array elements, which compare with a new element
	TSharedPtr<FJsonValue> WriteValue(const FProperty& Property, const void* Value, const void* Default)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
		{
			const UScriptStruct* Struct = StructProperty->Struct;
			if (Struct == FGameplayTag::StaticStruct())
			{
				const FGameplayTag& Tag = *static_cast<const FGameplayTag*>(Value);
				return MakeShared<FJsonValueString>(Tag.IsValid() ? Tag.ToString() : FString());
			}
			if (Struct == FGameplayTagContainer::StaticStruct())
			{
				TArray<TSharedPtr<FJsonValue>> Tags;
				for (const FGameplayTag& Tag : *static_cast<const FGameplayTagContainer*>(Value))
				{
					Tags.Add(MakeShared<FJsonValueString>(Tag.ToString()));
				}
				return MakeShared<FJsonValueArray>(Tags);
			}
			if (!HasTextForm(*Struct))
			{
				const FStructOnScope NewStruct(Default ? nullptr : Struct);
				const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				WriteProperties(*Struct, Value, Default ? Default : NewStruct.GetStructMemory(), *Out);
				return MakeShared<FJsonValueObject>(Out);
			}
		}
		else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
		{
			FScriptArrayHelper Helper(ArrayProperty, Value);
			TArray<TSharedPtr<FJsonValue>> Items;
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				Items.Add(WriteValue(*ArrayProperty->Inner, Helper.GetRawPtr(Index), nullptr));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		else if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(&Property))
		{
			return MakeShared<FJsonValueString>(SoftProperty->GetPropertyValue(Value).ToSoftObjectPath().ToString());
		}
		else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
		{
			const UObject* Object = ObjectProperty->GetObjectPropertyValue(Value);
			if (!Object)
			{
				return MakeShared<FJsonValueNull>();
			}
			if (IsInstanced(*ObjectProperty))
			{
				return WriteInstanced(*Object);
			}
			return MakeShared<FJsonValueString>(Object->GetPathName());
		}
		else if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&Property); NumericProperty && NumericProperty->IsFloatingPoint())
		{
			return MakeShared<FJsonValueNumberString>(
				FormatNumber(NumericProperty->GetFloatingPointPropertyValue(Value), NumericProperty->IsA<FFloatProperty>()));
		}

		return FJsonObjectConverter::UPropertyToJsonValue(const_cast<FProperty*>(&Property), Value);
	}

	// Every property that Filter accepts and that differs from Defaults, in declaration order
	void WriteProperties(const UStruct& Struct, const void* Data, const void* Defaults, FJsonObject& Out, FPropertyFilter Filter)
	{
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			const FProperty& Property = **It;
			if (IsSkipped(Property) || (Filter && !Filter(Property)))
			{
				continue;
			}

			const void* Value = Property.ContainerPtrToValuePtr<void>(Data);
			const void* Default = Defaults ? Property.ContainerPtrToValuePtr<void>(Defaults) : nullptr;
			if (Default && Property.Identical(Value, Default))
			{
				continue;
			}

			if (const TSharedPtr<FJsonValue> JsonValue = WriteValue(Property, Value, Default))
			{
				Out.SetField(GetKey(Property), JsonValue);
			}
		}
	}

	void AppendQuoted(const FString& Text, FString& Out)
	{
		Out += TEXT('"');
		for (const TCHAR Char : Text)
		{
			switch (Char)
			{
				case TEXT('"'):
					Out += TEXT("\\\"");
					break;
				case TEXT('\\'):
					Out += TEXT("\\\\");
					break;
				case TEXT('\n'):
					Out += TEXT("\\n");
					break;
				case TEXT('\r'):
					Out += TEXT("\\r");
					break;
				case TEXT('\t'):
					Out += TEXT("\\t");
					break;
				default:
					if (Char < 0x20)
					{
						Out += FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(Char));
					}
					else
					{
						Out += Char;
					}
			}
		}
		Out += TEXT('"');
	}

	void AppendIndent(int32 Depth, FString& Out)
	{
		for (int32 Level = 0; Level < Depth; ++Level)
		{
			Out += TEXT('\t');
		}
	}

	// Tab-indented JSON. Arrays of plain values stay on one line, so a position reads [400, 0].
	void AppendValue(const FJsonValue& Value, int32 Depth, FString& Out)
	{
		switch (Value.Type)
		{
			case EJson::Boolean:
				Out += Value.AsBool() ? TEXT("true") : TEXT("false");
				break;
			case EJson::Number:
				Out += Value.PreferStringRepresentation() ? Value.AsString() : FormatNumber(Value.AsNumber(), false);
				break;
			case EJson::String:
				AppendQuoted(Value.AsString(), Out);
				break;
			case EJson::Array:
			{
				const TArray<TSharedPtr<FJsonValue>>& Items = Value.AsArray();
				const bool bOneLine =
					Algo::AllOf(Items, [](const TSharedPtr<FJsonValue>& Item) { return Item->Type != EJson::Array && Item->Type != EJson::Object; });
				Out += TEXT('[');
				for (int32 Index = 0; Index < Items.Num(); ++Index)
				{
					if (Index > 0)
					{
						Out += bOneLine ? TEXT(", ") : TEXT(",");
					}
					if (!bOneLine)
					{
						Out += TEXT('\n');
						AppendIndent(Depth + 1, Out);
					}
					AppendValue(*Items[Index], Depth + 1, Out);
				}
				if (!bOneLine && !Items.IsEmpty())
				{
					Out += TEXT('\n');
					AppendIndent(Depth, Out);
				}
				Out += TEXT(']');
				break;
			}
			case EJson::Object:
			{
				Out += TEXT('{');
				bool bFirst = true;
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Value.AsObject()->Values)
				{
					Out += bFirst ? TEXT("\n") : TEXT(",\n");
					bFirst = false;
					AppendIndent(Depth + 1, Out);
					AppendQuoted(Field.Key, Out);
					Out += TEXT(": ");
					AppendValue(*Field.Value, Depth + 1, Out);
				}
				if (!bFirst)
				{
					Out += TEXT('\n');
					AppendIndent(Depth, Out);
				}
				Out += TEXT('}');
				break;
			}
			default:
				Out += TEXT("null");
				break;
		}
	}

	FVA_GraphAssetEditorApp* FindOpenEditor(const UVA_GraphAsset& Asset)
	{
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		IAssetEditorInstance* Instance = Subsystem ? Subsystem->FindEditorForAsset(const_cast<UVA_GraphAsset*>(&Asset), false) : nullptr;
		return Instance && Instance->GetEditorName() == FVA_GraphAssetEditorApp::ToolkitName ? static_cast<FVA_GraphAssetEditorApp*>(Instance) : nullptr;
	}

	// Places the nodes without a position in columns by their depth from Start, in the order the rules reach them, below any node they would
	// overlap. Nodes that Start does not reach go into a column after the last. The columns start at Start's position when it has one.
	void LayOutMissingPositions(TArray<FVA_GraphNode>& Nodes, TConstArrayView<int16> OutputTargets, const TBitArray<>& HasPosition)
	{
		if (HasPosition.Find(false) == INDEX_NONE)
		{
			return;
		}

		TArray<int32> Depths;
		Depths.Init(INDEX_NONE, Nodes.Num());
		TArray<int32> Order;
		Order.Reserve(Nodes.Num());
		Depths[0] = 0;
		Order.Add(0);
		for (int32 Head = 0; Head < Order.Num(); ++Head)
		{
			const FVA_GraphNode& Node = Nodes[Order[Head]];
			for (int32 Output = 0; Output < Node.NumOutputs; ++Output)
			{
				const int32 Target = OutputTargets[Node.FirstOutput + Output];
				if (Nodes.IsValidIndex(Target) && Depths[Target] == INDEX_NONE)
				{
					Depths[Target] = Depths[Order[Head]] + 1;
					Order.Add(Target);
				}
			}
		}
		const int32 UnreachedDepth = Depths[Order.Last()] + 1;
		for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
		{
			if (Depths[NodeIndex] == INDEX_NONE)
			{
				Depths[NodeIndex] = UnreachedDepth;
				Order.Add(NodeIndex);
			}
		}

		TArray<FBox2D> Placed;
		for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
		{
			if (HasPosition[NodeIndex])
			{
				Placed.Emplace(Nodes[NodeIndex].Position, Nodes[NodeIndex].Position + GetLayoutSize(Nodes[NodeIndex]));
			}
		}

		const FVector2D Origin = HasPosition[0] ? Nodes[0].Position : FVector2D::ZeroVector;
		TArray<double> ColumnBottoms;
		ColumnBottoms.Init(Origin.Y, UnreachedDepth + 1);
		for (const int32 NodeIndex : Order)
		{
			if (HasPosition[NodeIndex])
			{
				continue;
			}

			const FVector2D Size = GetLayoutSize(Nodes[NodeIndex]);
			FVector2D Position(Origin.X + Depths[NodeIndex] * ColumnStep, ColumnBottoms[Depths[NodeIndex]]);
			for (bool bMoved = true; bMoved;)
			{
				bMoved = false;
				for (const FBox2D& Other : Placed)
				{
					if (Position.X < Other.Max.X + LayoutGap && Other.Min.X < Position.X + Size.X + LayoutGap && Position.Y < Other.Max.Y + LayoutGap
						&& Other.Min.Y < Position.Y + Size.Y + LayoutGap)
					{
						Position.Y = Other.Max.Y + LayoutGap;
						bMoved = true;
					}
				}
			}

			Nodes[NodeIndex].Position = Position;
			Placed.Emplace(Position, Position + Size);
			ColumnBottoms[Depths[NodeIndex]] = Position.Y + Size.Y + LayoutGap;
		}
	}

	// Reads JSON values into properties and collects the import's warnings
	class FReader
	{
	public:
		FReader(const FVA_ComboGraphJsonImportOptions& InOptions, FVA_ComboGraphJsonImportReport& InReport) : Options(InOptions), Report(InReport) {}

		void Warn(const FString& Path, const FText& Message)
		{
			Report.Warnings.Add(FText::Format(LOCTEXT("Warning", "{0}: {1}"), FText::FromString(Path), Message));
		}

		// Reads every key of Json except FixedKeys into the property of the same name. Instanced objects are created in Outer.
		void ReadProperties(const UStruct& Struct, void* Data, UObject* Outer, const FJsonObject& Json, const FString& Path,
			TConstArrayView<const TCHAR*> FixedKeys = {}, FPropertyFilter Filter = nullptr)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Json.Values)
			{
				if (Algo::AnyOf(FixedKeys, [&Field](const TCHAR* Key) { return Field.Key.Equals(Key, ESearchCase::CaseSensitive); }))
				{
					continue;
				}

				const FString FieldPath = JoinPath(Path, Field.Key);
				const FProperty* Property = FindProperty(Struct, Field.Key, Filter);
				if (!Property)
				{
					Warn(FieldPath, LOCTEXT("UnknownField", "unknown field, it was ignored."));
					continue;
				}
				ReadValue(*Property, Property->ContainerPtrToValuePtr<void>(Data), Outer, Field.Value, FieldPath);
			}
		}

		TOptional<FVector2D> ReadPosition(const FJsonObject& Json, const TCHAR* Key, const FString& Path)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			double X = 0.0;
			double Y = 0.0;
			if (Json.TryGetArrayField(Key, Values) && Values->Num() == 2 && (*Values)[0]->TryGetNumber(X) && (*Values)[1]->TryGetNumber(Y))
			{
				return FVector2D(X, Y);
			}
			if (Json.HasField(Key))
			{
				Warn(JoinPath(Path, Key), LOCTEXT("BadPosition", "not an [x, y] array. The auto-layout places the node."));
			}
			return {};
		}

	private:
		static const FProperty* FindProperty(const UStruct& Struct, const FString& Key, FPropertyFilter Filter)
		{
			for (TFieldIterator<FProperty> It(&Struct); It; ++It)
			{
				if (!IsSkipped(**It) && (!Filter || Filter(**It)) && GetKey(**It).Equals(Key, ESearchCase::IgnoreCase))
				{
					return *It;
				}
			}
			return nullptr;
		}

		FString Remap(const FString& Path) const
		{
			FString Result = Path;
			for (const TPair<FString, FString>& Remap : Options.Remaps)
			{
				if (!Remap.Key.IsEmpty() && Result.StartsWith(Remap.Key, ESearchCase::CaseSensitive))
				{
					Result = Remap.Value + Result.RightChop(Remap.Key.Len());
				}
			}
			return Result;
		}

		// A loaded object, or one loaded from its package, after the remaps. A missing or mismatched object warns and gives nullptr.
		UObject* ResolveObject(const FString& Text, const UClass& ExpectedClass, const FString& Path)
		{
			FString ObjectPath = Remap(FPackageName::ExportTextPathToObjectPath(Text));
			if (ObjectPath.IsEmpty() || ObjectPath == TEXT("None"))
			{
				return nullptr;
			}
			if (!ObjectPath.Contains(TEXT(".")))
			{
				ObjectPath += TEXT(".") + FPackageName::GetShortName(ObjectPath);
			}

			UObject* Object = nullptr;
			if (FPackageName::IsValidObjectPath(ObjectPath))
			{
				Object = FindObject<UObject>(nullptr, *ObjectPath);
				const FString PackageName = FPackageName::ObjectPathToPackageName(ObjectPath);
				if (!Object && !PackageName.StartsWith(TEXT("/Script/")) && FPackageName::DoesPackageExist(PackageName))
				{
					Object = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
				}
			}

			if (!Object)
			{
				Warn(Path, FText::Format(LOCTEXT("MissingObject", "{0} was not found. The field is empty."), FText::FromString(ObjectPath)));
				return nullptr;
			}
			if (!Object->IsA(&ExpectedClass))
			{
				Warn(Path, FText::Format(LOCTEXT("WrongClass", "{0} is a {1}, not a {2}. The field is empty."), FText::FromString(ObjectPath),
							   FText::FromString(Object->GetClass()->GetName()), FText::FromString(ExpectedClass.GetName())));
				return nullptr;
			}
			return Object;
		}

		UObject* ReadInstanced(const FObjectPropertyBase& Property, UObject* Outer, const FJsonObject& Json, const FString& Path)
		{
			FString ClassPath;
			if (!Json.TryGetStringField(TEXT("class"), ClassPath))
			{
				Warn(Path, LOCTEXT("NoClass", "the object has no class. The field is empty."));
				return nullptr;
			}

			const FString ClassFieldPath = JoinPath(Path, TEXT("class"));
			UClass* Class = Cast<UClass>(ResolveObject(ClassPath, *UClass::StaticClass(), ClassFieldPath));
			if (!Class)
			{
				return nullptr;
			}
			if (!Class->IsChildOf(Property.PropertyClass) || Class->HasAnyClassFlags(CLASS_Abstract))
			{
				Warn(ClassFieldPath, FText::Format(LOCTEXT("WrongInstancedClass", "{0} is not a {1} class that can be created. The field is empty."),
										 FText::FromString(ClassPath), FText::FromString(Property.PropertyClass->GetName())));
				return nullptr;
			}

			UObject* Object = NewObject<UObject>(Outer, Class, NAME_None, RF_Transactional);
			ReadProperties(*Class, Object, Object, Json, Path, {TEXT("class")});
			return Object;
		}

		FGameplayTag ReadTag(const FString& TagName, const FString& Path)
		{
			const FGameplayTag Tag = TagName.IsEmpty() ? FGameplayTag() : FGameplayTag::RequestGameplayTag(FName(*TagName), false);
			if (!TagName.IsEmpty() && !Tag.IsValid())
			{
				Warn(Path, FText::Format(LOCTEXT("UnknownTag", "{0} is not a gameplay tag. It was left out."), FText::FromString(TagName)));
			}
			return Tag;
		}

		void ReadValue(const FProperty& Property, void* Value, UObject* Outer, const TSharedPtr<FJsonValue>& Json, const FString& Path)
		{
			if (Json->IsNull())
			{
				Property.ClearValue(Value);
				return;
			}

			FString Text;
			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
			{
				const UScriptStruct* Struct = StructProperty->Struct;
				if (Struct == FGameplayTag::StaticStruct() && Json->TryGetString(Text))
				{
					*static_cast<FGameplayTag*>(Value) = ReadTag(Text, Path);
					return;
				}
				if (Struct == FGameplayTagContainer::StaticStruct() && Json->TryGetArray(Items))
				{
					FGameplayTagContainer& Tags = *static_cast<FGameplayTagContainer*>(Value);
					Tags.Reset();
					for (int32 Index = 0; Index < Items->Num(); ++Index)
					{
						const FString ItemPath = FString::Printf(TEXT("%s[%d]"), *Path, Index);
						const FGameplayTag Tag = (*Items)[Index]->TryGetString(Text) ? ReadTag(Text, ItemPath) : FGameplayTag();
						if (Tag.IsValid())
						{
							Tags.AddTag(Tag);
						}
					}
					return;
				}
				if (!HasTextForm(*Struct) && Json->TryGetObject(Object))
				{
					ReadProperties(*Struct, Value, Outer, **Object, Path);
					return;
				}
				if (HasTextForm(*Struct) && FJsonObjectConverter::JsonValueToUProperty(Json, const_cast<FProperty*>(&Property), Value))
				{
					return;
				}
			}
			else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
			{
				if (Json->TryGetArray(Items))
				{
					FScriptArrayHelper Helper(ArrayProperty, Value);
					Helper.EmptyAndAddValues(Items->Num());
					for (int32 Index = 0; Index < Items->Num(); ++Index)
					{
						ReadValue(*ArrayProperty->Inner, Helper.GetRawPtr(Index), Outer, (*Items)[Index], FString::Printf(TEXT("%s[%d]"), *Path, Index));
					}
					return;
				}
			}
			else if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(&Property))
			{
				if (Json->TryGetString(Text))
				{
					const FSoftObjectPath ObjectPath(Remap(Text));
					SoftProperty->SetPropertyValue(Value, FSoftObjectPtr(ObjectPath));
					if (!ObjectPath.IsNull() && !ObjectPath.ResolveObject() && !FPackageName::DoesPackageExist(ObjectPath.GetLongPackageName()))
					{
						Warn(Path,
							FText::Format(LOCTEXT("MissingSoftObject", "{0} was not found. The path is kept."), FText::FromString(ObjectPath.ToString())));
					}
					return;
				}
			}
			else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
			{
				if (IsInstanced(*ObjectProperty))
				{
					if (Json->TryGetObject(Object))
					{
						ObjectProperty->SetObjectPropertyValue(Value, ReadInstanced(*ObjectProperty, Outer, **Object, Path));
						return;
					}
				}
				else if (Json->TryGetString(Text))
				{
					UObject* Resolved = ResolveObject(Text, *ObjectProperty->PropertyClass, Path);
					const FClassProperty* ClassProperty = CastField<FClassProperty>(ObjectProperty);
					if (Resolved && ClassProperty && !CastChecked<UClass>(Resolved)->IsChildOf(ClassProperty->MetaClass))
					{
						Warn(Path, FText::Format(LOCTEXT("WrongMetaClass", "{0} is not a {1} class. The field is empty."), FText::FromString(Text),
									   FText::FromString(ClassProperty->MetaClass->GetName())));
						Resolved = nullptr;
					}
					ObjectProperty->SetObjectPropertyValue(Value, Resolved);
					return;
				}
			}
			else if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&Property); NumericProperty && NumericProperty->IsFloatingPoint())
			{
				double Number = 0.0;
				if (Json->TryGetNumber(Number))
				{
					NumericProperty->SetFloatingPointPropertyValue(Value, Number);
					return;
				}
			}
			else if (FJsonObjectConverter::JsonValueToUProperty(Json, const_cast<FProperty*>(&Property), Value))
			{
				return;
			}

			Warn(Path, LOCTEXT("WrongType", "the value has the wrong type. The field keeps its default."));
		}

		const FVA_ComboGraphJsonImportOptions& Options;
		FVA_ComboGraphJsonImportReport& Report;
	};

	struct FPendingNode
	{
		TSharedPtr<FJsonObject> Json;
		FString Id;
		// The id, or nodes[index] without one, for warnings
		FString Path;
		FGuid Guid;
		TOptional<FVector2D> Position;
		EVA_GraphNodeType NodeType = EVA_GraphNodeType::Unknown;
		bool bMatched = false;
	};

	void ShowToast(const FText& Text, const FText& SubText, bool bSucceeded, bool bWithLogButton)
	{
		FNotificationInfo Info(Text);
		Info.SubText = SubText;
		Info.ExpireDuration = 8.f;
		Info.bUseThrobber = false;
		Info.WidthOverride = 480.f;
		Info.DefaultState = bSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail;
		if (bWithLogButton)
		{
			Info.ButtonDetails.Add(FNotificationButtonInfo(LOCTEXT("ShowLog", "Show log"), LOCTEXT("ShowLogTooltip", "Open the Combo Graph message log"),
				FSimpleDelegate::CreateStatic(&FVA_ComboGraphSaveChecks::OpenLog), SNotificationItem::CS_None));
		}
		FVA_ComboGraphSaveChecks::ShowToast(Info);
	}

	const TCHAR* FileTypes = TEXT("JSON (*.json)|*.json");
} // namespace VA_ComboGraphJsonPrivate

FString VA_ComboGraphJson::ExportGraph(const UVA_GraphAsset& Asset)
{
	using namespace VA_ComboGraphJsonPrivate;

	if (FVA_GraphAssetEditorApp* App = FindOpenEditor(Asset))
	{
		App->UpdateWorkingAssetFromGraph();
	}

	const TArray<FString> Ids = MakeNodeIds(Asset);
	auto GetId = [&Ids](int32 NodeIndex)
	{
		return Ids.IsValidIndex(NodeIndex) ? Ids[NodeIndex] : FString();
	};

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("schema"), Schema);
	Root->SetNumberField(TEXT("version"), Version);
	Root->SetStringField(TEXT("asset"), Asset.GetPackage()->GetName());
	WriteProperties(*UVA_GraphAsset::StaticClass(), &Asset, GetDefault<UVA_GraphAsset>(), *Root, &IsRuntimeProperty);

	const int32 StartIndex = Asset.StartNodeIndex;
	const bool bHasStart = Asset.Nodes.IsValidIndex(StartIndex) && Asset.Nodes[StartIndex].NodeType == EVA_GraphNodeType::StartNode;
	if (const FString StartId = bHasStart ? GetId(Asset.GetOutputTarget(StartIndex, 0)) : FString(); !StartId.IsEmpty())
	{
		Root->SetStringField(TEXT("start"), StartId);
	}

	TArray<TSharedPtr<FJsonValue>> Nodes;
	for (int32 NodeIndex = 0; NodeIndex < Asset.Nodes.Num(); ++NodeIndex)
	{
		const FVA_GraphNode& Node = Asset.Nodes[NodeIndex];
		const TCHAR* TypeName = GetTypeName(Node.NodeType);
		if (!TypeName)
		{
			continue;
		}

		const UVA_GraphNodeInfoBase* Info = Node.NodeInfo;
		const TSharedRef<FJsonObject> JsonNode = MakeShared<FJsonObject>();
		JsonNode->SetStringField(TEXT("id"), Ids[NodeIndex]);
		if (Info && Info->NodeGuid.IsValid())
		{
			JsonNode->SetStringField(TEXT("guid"), Info->NodeGuid.ToString());
		}
		JsonNode->SetStringField(TEXT("type"), TypeName);
		if (Info && !Info->NodeName.IsNone())
		{
			JsonNode->SetStringField(TEXT("name"), Info->NodeName.ToString());
		}
		JsonNode->SetField(TEXT("position"), MakePosition(Node.Position));

		// A transition node names its target by guid, which the editor resolves on save. A link names a node of the asset it links to by that
		// asset's ids, and leaves "to" out for the asset's first node.
		if (const UVA_GraphTransitionNodeInfo* TransitionInfo = Cast<UVA_GraphTransitionNodeInfo>(Info))
		{
			const UVA_GraphAsset& TargetAsset = TransitionInfo->TargetGraph ? *TransitionInfo->TargetGraph : Asset;
			const FGuid& TargetGuid = TransitionInfo->TargetNodeGuid;
			const int32 TargetIndex = TargetGuid.IsValid() ? TargetAsset.Nodes.IndexOfByPredicate([&TargetGuid](const FVA_GraphNode& Other)
																 { return Other.NodeInfo && Other.NodeInfo->NodeGuid == TargetGuid; })
														   : INDEX_NONE;
			const TArray<FString> LinkedIds = &TargetAsset != &Asset ? MakeNodeIds(TargetAsset) : TArray<FString>();
			const TArray<FString>& TargetIds = &TargetAsset != &Asset ? LinkedIds : Ids;
			if (TargetIds.IsValidIndex(TargetIndex) && !TargetIds[TargetIndex].IsEmpty())
			{
				JsonNode->SetStringField(TEXT("to"), TargetIds[TargetIndex]);
			}
		}

		if (Info)
		{
			WriteProperties(*Info->GetClass(), Info, Info->GetClass()->GetDefaultObject(), *JsonNode);
		}

		const UVA_GraphNodeInfo* ComboInfo = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Info) : nullptr;
		if (ComboInfo && !ComboInfo->Transitions.IsEmpty())
		{
			const FVA_NodeTransitionRule DefaultRule;
			TArray<TSharedPtr<FJsonValue>> Rules;
			for (int32 RuleIndex = 0; RuleIndex < ComboInfo->Transitions.Num(); ++RuleIndex)
			{
				const TSharedRef<FJsonObject> JsonRule = MakeShared<FJsonObject>();
				if (const FString TargetId = GetId(Asset.GetOutputTarget(NodeIndex, RuleIndex)); !TargetId.IsEmpty())
				{
					JsonRule->SetStringField(TEXT("to"), TargetId);
				}
				WriteProperties(*FVA_NodeTransitionRule::StaticStruct(), &ComboInfo->Transitions[RuleIndex], &DefaultRule, *JsonRule);
				Rules.Add(MakeShared<FJsonValueObject>(JsonRule));
			}
			JsonNode->SetArrayField(TEXT("transitions"), Rules);
		}

		Nodes.Add(MakeShared<FJsonValueObject>(JsonNode));
	}
	Root->SetArrayField(TEXT("nodes"), Nodes);

	const TSharedRef<FJsonObject> Editor = MakeShared<FJsonObject>();
	if (bHasStart)
	{
		Editor->SetField(TEXT("startPosition"), MakePosition(Asset.Nodes[StartIndex].Position));
	}
	WriteProperties(*UVA_GraphAsset::StaticClass(), &Asset, GetDefault<UVA_GraphAsset>(), *Editor, &IsEditorProperty);
	if (!Editor->Values.IsEmpty())
	{
		Root->SetObjectField(TEXT("editor"), Editor);
	}

	FString Json;
	AppendValue(FJsonValueObject(Root), 0, Json);
	Json += TEXT('\n');
	return Json;
}

bool VA_ComboGraphJson::ImportGraph(
	UVA_GraphAsset& Asset, const FString& Json, const FVA_ComboGraphJsonImportOptions& Options, FVA_ComboGraphJsonImportReport& OutReport)
{
	using namespace VA_ComboGraphJsonPrivate;

	OutReport = FVA_ComboGraphJsonImportReport();
	FReader Reader(Options, OutReport);

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(JsonReader, Root) || !Root)
	{
		OutReport.Error = FText::Format(LOCTEXT("NotJson", "The text is not a JSON object. {0}"), FText::FromString(JsonReader->GetErrorMessage()));
		return false;
	}

	FString SchemaName;
	Root->TryGetStringField(TEXT("schema"), SchemaName);
	if (SchemaName != Schema)
	{
		OutReport.Error = FText::Format(
			LOCTEXT("WrongSchema", "The schema is \"{0}\". This reader reads \"{1}\"."), FText::FromString(SchemaName), FText::FromString(Schema));
		return false;
	}

	int32 FileVersion = 0;
	if (!Root->TryGetNumberField(TEXT("version"), FileVersion))
	{
		OutReport.Error = LOCTEXT("NoVersion", "The JSON has no version.");
		return false;
	}
	if (FileVersion > Version)
	{
		OutReport.Error = FText::Format(LOCTEXT("NewerVersion", "The JSON has version {0}. This reader reads version {1} and older."),
			FText::AsNumber(FileVersion), FText::AsNumber(Version));
		return false;
	}

	// The nodes, their ids, guids and positions
	TArray<FPendingNode> Pending;
	const TArray<TSharedPtr<FJsonValue>>* JsonNodes = nullptr;
	Root->TryGetArrayField(TEXT("nodes"), JsonNodes);
	int32 NumOutputs = 1;
	for (int32 Index = 0; JsonNodes && Index < JsonNodes->Num(); ++Index)
	{
		const FString IndexPath = FString::Printf(TEXT("nodes[%d]"), Index);
		const TSharedPtr<FJsonObject>* JsonNode = nullptr;
		if (!(*JsonNodes)[Index]->TryGetObject(JsonNode))
		{
			Reader.Warn(IndexPath, LOCTEXT("NodeNotObject", "not an object, it was skipped."));
			continue;
		}

		FPendingNode Node;
		Node.Json = *JsonNode;
		Node.Json->TryGetStringField(TEXT("id"), Node.Id);
		Node.Path = Node.Id.IsEmpty() ? IndexPath : Node.Id;

		FString TypeName;
		Node.Json->TryGetStringField(TEXT("type"), TypeName);
		Node.NodeType = ParseType(TypeName);
		if (Node.NodeType == EVA_GraphNodeType::Unknown)
		{
			Reader.Warn(JoinPath(Node.Path, TEXT("type")),
				FText::Format(LOCTEXT("UnknownType", "\"{0}\" is not combo, transition or end. The node was skipped."), FText::FromString(TypeName)));
			continue;
		}

		FString GuidText;
		if (Node.Json->TryGetStringField(TEXT("guid"), GuidText) && !FGuid::Parse(GuidText, Node.Guid))
		{
			Reader.Warn(JoinPath(Node.Path, TEXT("guid")), LOCTEXT("BadGuid", "not a guid. The node gets a new one."));
		}
		Node.Position = Reader.ReadPosition(*Node.Json, TEXT("position"), Node.Path);

		const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
		const int32 NumRules = Node.NodeType == EVA_GraphNodeType::ComboNode && Node.Json->TryGetArrayField(TEXT("transitions"), Rules) ? Rules->Num() : 0;
		if (NumRules > FVA_ComboStepData::MaxTransitionIndex + 1)
		{
			OutReport.Error = FText::Format(LOCTEXT("TooManyTransitions", "Node {0} has {1} transitions, combo steps address at most {2}."),
				FText::FromString(Node.Path), NumRules, FVA_ComboStepData::MaxTransitionIndex + 1);
			return false;
		}
		NumOutputs += Node.NodeType == EVA_GraphNodeType::TransitionNode ? 1 : NumRules;
		Pending.Add(MoveTemp(Node));
	}

	if (Pending.Num() + 1 > FVA_ComboStepData::MaxNodeIndex + 1 || NumOutputs > MAX_int16)
	{
		OutReport.Error =
			FText::Format(LOCTEXT("TooManyNodes", "The JSON has {0} nodes and {1} outputs, combo steps address at most {2} nodes and {3} outputs."),
				Pending.Num() + 1, NumOutputs, FVA_ComboStepData::MaxNodeIndex + 1, MAX_int16);
		return false;
	}

	// An open editor's graph is the asset's current content
	FVA_GraphAssetEditorApp* App = FindOpenEditor(Asset);
	if (App)
	{
		App->UpdateWorkingAssetFromGraph();
	}

	// Nodes match the asset's nodes by guid, then by id, and keep the matched node's guid. A new node keeps its guid unless another node has it.
	const TArray<FString> OldIds = MakeNodeIds(Asset);
	TBitArray<> OldMatched(false, Asset.Nodes.Num());
	TSet<FGuid> UsedGuids;
	auto Match = [&Asset, &OldMatched, &UsedGuids](FPendingNode& Node, TFunctionRef<bool(int32)> IsMatch)
	{
		for (int32 OldIndex = 0; OldIndex < Asset.Nodes.Num(); ++OldIndex)
		{
			const UVA_GraphNodeInfoBase* OldInfo = Asset.Nodes[OldIndex].NodeInfo;
			if (!OldMatched[OldIndex] && OldInfo && OldInfo->NodeGuid.IsValid() && IsMatch(OldIndex))
			{
				OldMatched[OldIndex] = true;
				Node.bMatched = true;
				Node.Guid = OldInfo->NodeGuid;
				UsedGuids.Add(Node.Guid);
				return;
			}
		}
	};
	for (FPendingNode& Node : Pending)
	{
		if (Node.Guid.IsValid())
		{
			Match(Node, [&Asset, &Node](int32 OldIndex) { return Asset.Nodes[OldIndex].NodeInfo->NodeGuid == Node.Guid; });
		}
	}
	for (FPendingNode& Node : Pending)
	{
		if (!Node.bMatched && !Node.Id.IsEmpty())
		{
			Match(Node, [&OldIds, &Node](int32 OldIndex) { return OldIds[OldIndex] == Node.Id; });
		}
	}
	for (FPendingNode& Node : Pending)
	{
		if (!Node.bMatched)
		{
			if (!Node.Guid.IsValid() || UsedGuids.Contains(Node.Guid))
			{
				Node.Guid = FGuid::NewGuid();
			}
			UsedGuids.Add(Node.Guid);
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("ImportTransaction", "Import Combo Graph JSON"));
	Asset.SetFlags(RF_Transactional);
	Asset.Modify();

	// Every setting back to its default, then the JSON's values
	const UVA_GraphAsset* Defaults = GetDefault<UVA_GraphAsset>();
	for (TFieldIterator<FProperty> It(UVA_GraphAsset::StaticClass()); It; ++It)
	{
		if (!IsSkipped(**It))
		{
			It->CopyCompleteValue_InContainer(&Asset, Defaults);
		}
	}
	Reader.ReadProperties(*UVA_GraphAsset::StaticClass(), &Asset, &Asset, *Root, FString(),
		{TEXT("schema"), TEXT("version"), TEXT("asset"), TEXT("start"), TEXT("nodes"), TEXT("editor")}, &IsRuntimeProperty);

	TOptional<FVector2D> StartPosition;
	const TSharedPtr<FJsonObject>* Editor = nullptr;
	if (Root->TryGetObjectField(TEXT("editor"), Editor))
	{
		StartPosition = Reader.ReadPosition(**Editor, TEXT("startPosition"), TEXT("editor"));
		Reader.ReadProperties(*UVA_GraphAsset::StaticClass(), &Asset, &Asset, **Editor, TEXT("editor"), {TEXT("startPosition")}, &IsEditorProperty);
	}

	// Start first, then the nodes in JSON order
	TArray<FVA_GraphNode> Nodes;
	Nodes.Reserve(Pending.Num() + 1);
	TBitArray<> HasPosition;
	FVA_GraphNode& StartNode = Nodes.AddDefaulted_GetRef();
	StartNode.NodeType = EVA_GraphNodeType::StartNode;
	StartNode.NumOutputs = 1;
	StartNode.Position = StartPosition.Get(FVector2D::ZeroVector);
	HasPosition.Add(StartPosition.IsSet());

	TMap<FString, int32> IdToIndex;
	for (const FPendingNode& Node : Pending)
	{
		if (!Node.Id.IsEmpty())
		{
			if (IdToIndex.Contains(Node.Id))
			{
				Reader.Warn(JoinPath(Node.Path, TEXT("id")), LOCTEXT("RepeatedId", "an earlier node has this id. Transitions to it go to that node."));
			}
			else
			{
				IdToIndex.Add(Node.Id, Nodes.Num());
			}
		}

		UVA_GraphNodeInfoBase* Info = NewObject<UVA_GraphNodeInfoBase>(&Asset, GetNodeInfoClass(Node.NodeType), NAME_None, RF_Transactional);
		FString Name;
		if (Node.Json->TryGetStringField(TEXT("name"), Name))
		{
			Info->NodeName = FName(*Name);
		}
		Info->NodeGuid = Node.Guid;

		TArray<const TCHAR*, TInlineAllocator<6>> FixedKeys = {TEXT("id"), TEXT("guid"), TEXT("type"), TEXT("name"), TEXT("position")};
		if (Node.NodeType == EVA_GraphNodeType::ComboNode)
		{
			FixedKeys.Add(TEXT("transitions"));
		}
		else if (Node.NodeType == EVA_GraphNodeType::TransitionNode)
		{
			FixedKeys.Add(TEXT("to"));
		}
		Reader.ReadProperties(*Info->GetClass(), Info, Info, *Node.Json, Node.Path, FixedKeys);

		FVA_GraphNode& NewNode = Nodes.AddDefaulted_GetRef();
		NewNode.NodeInfo = Info;
		NewNode.NodeType = Node.NodeType;
		NewNode.Position = Node.Position.Get(FVector2D::ZeroVector);
		HasPosition.Add(Node.Position.IsSet());
	}

	auto ResolveId = [&Reader, &IdToIndex](const FJsonObject& Json, const FString& Path) -> int16
	{
		FString Id;
		if (!Json.TryGetStringField(TEXT("to"), Id) || Id.IsEmpty())
		{
			return INDEX_NONE;
		}
		if (const int32* Index = IdToIndex.Find(Id))
		{
			return static_cast<int16>(*Index);
		}
		Reader.Warn(
			JoinPath(Path, TEXT("to")), FText::Format(LOCTEXT("UnknownId", "no node has the id \"{0}\". The output is unconnected."), FText::FromString(Id)));
		return INDEX_NONE;
	};

	// The guid of the node of LinkedAsset that a link's "to" names by that asset's ids. No guid enters the asset's first node.
	auto ResolveLinkId = [&Reader](const UVA_GraphAsset& LinkedAsset, const FJsonObject& Json, const FString& Path) -> FGuid
	{
		FString Id;
		if (!Json.TryGetStringField(TEXT("to"), Id) || Id.IsEmpty())
		{
			return FGuid();
		}
		const UVA_GraphNodeInfoBase* Info = LinkedAsset.GetNodeInfo(MakeNodeIds(LinkedAsset).IndexOfByKey(Id));
		if (Info && Info->NodeGuid.IsValid())
		{
			return Info->NodeGuid;
		}
		Reader.Warn(JoinPath(Path, TEXT("to")), FText::Format(LOCTEXT("UnknownLinkId", "no node of {0} has the id \"{1}\". The link enters its first node."),
													FText::FromName(LinkedAsset.GetFName()), FText::FromString(Id)));
		return FGuid();
	};

	// Outputs: Start's, then each combo node's in rule order and each transition node's target
	TArray<int16> OutputTargets;
	OutputTargets.Reserve(NumOutputs);
	{
		FString StartId;
		Root->TryGetStringField(TEXT("start"), StartId);
		const int32* StartTarget = StartId.IsEmpty() ? nullptr : IdToIndex.Find(StartId);
		if (!StartId.IsEmpty() && !StartTarget)
		{
			Reader.Warn(TEXT("start"), FText::Format(LOCTEXT("UnknownStart", "no node has the id \"{0}\". Start is unconnected."), FText::FromString(StartId)));
		}
		OutputTargets.Add(static_cast<int16>(StartTarget ? *StartTarget : INDEX_NONE));
	}

	for (int32 PendingIndex = 0; PendingIndex < Pending.Num(); ++PendingIndex)
	{
		const FPendingNode& Node = Pending[PendingIndex];
		FVA_GraphNode& NewNode = Nodes[PendingIndex + 1];
		NewNode.FirstOutput = static_cast<int16>(OutputTargets.Num());

		if (UVA_GraphNodeInfo* ComboInfo = Cast<UVA_GraphNodeInfo>(NewNode.NodeInfo))
		{
			const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
			Node.Json->TryGetArrayField(TEXT("transitions"), Rules);
			for (int32 RuleIndex = 0; Rules && RuleIndex < Rules->Num(); ++RuleIndex)
			{
				const FString RulePath = FString::Printf(TEXT("%s.transitions[%d]"), *Node.Path, RuleIndex);
				const TSharedPtr<FJsonObject>* JsonRule = nullptr;
				if (!(*Rules)[RuleIndex]->TryGetObject(JsonRule))
				{
					Reader.Warn(RulePath, LOCTEXT("RuleNotObject", "not an object, it was skipped."));
					continue;
				}

				FVA_NodeTransitionRule& Rule = ComboInfo->Transitions.AddDefaulted_GetRef();
				Rule.EditorId = FGuid::NewGuid();
				Reader.ReadProperties(*FVA_NodeTransitionRule::StaticStruct(), &Rule, ComboInfo, **JsonRule, RulePath, {TEXT("to")});
				OutputTargets.Add(ResolveId(**JsonRule, RulePath));
			}
			NewNode.NumOutputs = static_cast<uint8>(ComboInfo->Transitions.Num());
		}
		else if (UVA_GraphTransitionNodeInfo* TransitionInfo = Cast<UVA_GraphTransitionNodeInfo>(NewNode.NodeInfo))
		{
			// A link keeps output 0 unconnected, and UVA_GraphAsset::GetTransitionTarget finds the node it enters
			const UVA_GraphAsset* LinkedAsset = TransitionInfo->TargetGraph;
			if (LinkedAsset && LinkedAsset != &Asset)
			{
				TransitionInfo->TargetNodeGuid = ResolveLinkId(*LinkedAsset, *Node.Json, Node.Path);
				OutputTargets.Add(INDEX_NONE);
			}
			else
			{
				const int16 Target = ResolveId(*Node.Json, Node.Path);
				TransitionInfo->TargetNodeGuid = Target != INDEX_NONE ? Nodes[Target].NodeInfo->NodeGuid : FGuid();
				OutputTargets.Add(LinkedAsset ? INDEX_NONE : Target);
			}
			NewNode.NumOutputs = 1;
		}
	}

	LayOutMissingPositions(Nodes, OutputTargets, HasPosition);

	Asset.Nodes = MoveTemp(Nodes);
	Asset.OutputTargets = MoveTemp(OutputTargets);
	Asset.StartNodeIndex = 0;
	Asset.RebuildLookups();

	if (App)
	{
		App->RebuildGraphFromAsset();
	}

	VA_GraphValidation::Validate(Asset, OutReport.Issues);
	return true;
}

TArray<FString> VA_ComboGraphJson::MakeNodeIds(const UVA_GraphAsset& Asset)
{
	return VA_ComboGraphJsonPrivate::MakeNodeIds(Asset);
}

bool VA_ComboGraphJson::SaveToFile(const UVA_GraphAsset& Asset, const FString& Filename)
{
	return FFileHelper::SaveStringToFile(ExportGraph(Asset), *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool VA_ComboGraphJson::ImportWithReport(UVA_GraphAsset& Asset, const FString& Json, const FVA_ComboGraphJsonImportOptions& Options)
{
	using namespace VA_ComboGraphJsonPrivate;

	const FText AssetName = FText::FromName(Asset.GetFName());
	FVA_ComboGraphJsonImportReport Report;
	if (!ImportGraph(Asset, Json, Options, Report))
	{
		ShowToast(FText::Format(LOCTEXT("ImportRefused", "{0}: the JSON was not imported"), AssetName), Report.Error, false, false);
		return false;
	}

	FVA_ComboGraphSaveChecks::ReportIssues(Asset, Report.Issues);
	if (!Report.Warnings.IsEmpty())
	{
		FMessageLog Log(FVA_ComboGraphSaveChecks::LogName);
		Log.SuppressLoggingToOutputLog(true);
		for (const FText& Warning : Report.Warnings)
		{
			Log.Warning(Warning);
		}
	}

	const int32 NumErrors = VA_GraphValidation::CountErrors(Report.Issues);
	ShowToast(FText::Format(LOCTEXT("Imported", "{0} imported from JSON"), AssetName),
		FText::Format(LOCTEXT("ImportSummary", "{0} import {0}|plural(one=warning,other=warnings). Validation: {1} {1}|plural(one=error,other=errors), {2} "
											   "{2}|plural(one=warning,other=warnings)."),
			Report.Warnings.Num(), NumErrors, Report.Issues.Num() - NumErrors),
		NumErrors == 0, true);
	return true;
}

void VA_ComboGraphJson::ExportToFilesWithDialog(TConstArrayView<UVA_GraphAsset*> Assets)
{
	using namespace VA_ComboGraphJsonPrivate;

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (Assets.IsEmpty() || !DesktopPlatform)
	{
		return;
	}

	const void* ParentWindow = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	const FString DefaultPath = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_EXPORT);
	TArray<FString> Filenames;
	if (Assets.Num() == 1)
	{
		if (!DesktopPlatform->SaveFileDialog(ParentWindow, LOCTEXT("ExportTitle", "Export Combo Graph JSON").ToString(), DefaultPath,
				Assets[0]->GetName() + TEXT(".json"), FileTypes, EFileDialogFlags::None, Filenames)
			|| Filenames.IsEmpty())
		{
			return;
		}
	}
	else
	{
		FString Folder;
		if (!DesktopPlatform->OpenDirectoryDialog(ParentWindow, LOCTEXT("ExportFolderTitle", "Export Combo Graphs as JSON").ToString(), DefaultPath, Folder))
		{
			return;
		}
		for (const UVA_GraphAsset* Asset : Assets)
		{
			Filenames.Add(FPaths::Combine(Folder, Asset->GetName() + TEXT(".json")));
		}
	}
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::GENERIC_EXPORT, FPaths::GetPath(Filenames[0]));

	int32 NumSaved = 0;
	for (int32 Index = 0; Index < Assets.Num(); ++Index)
	{
		NumSaved += SaveToFile(*Assets[Index], Filenames[Index]) ? 1 : 0;
	}
	ShowToast(FText::Format(LOCTEXT("Exported", "Exported {0} of {1} combo {1}|plural(one=graph,other=graphs) as JSON"), NumSaved, Assets.Num()),
		FText::FromString(FPaths::GetPath(Filenames[0])), NumSaved == Assets.Num(), false);
}

void VA_ComboGraphJson::ImportFromFileWithDialog(UVA_GraphAsset& Asset)
{
	using namespace VA_ComboGraphJsonPrivate;

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	TArray<FString> Filenames;
	if (!DesktopPlatform
		|| !DesktopPlatform->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			LOCTEXT("ImportTitle", "Import Combo Graph JSON").ToString(), FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_IMPORT), FString(),
			FileTypes, EFileDialogFlags::None, Filenames)
		|| Filenames.IsEmpty())
	{
		return;
	}
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::GENERIC_IMPORT, FPaths::GetPath(Filenames[0]));

	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Filenames[0]))
	{
		ShowToast(FText::Format(LOCTEXT("ReadFailed", "{0} could not be read"), FText::FromString(Filenames[0])), FText(), false, false);
		return;
	}
	ImportWithReport(Asset, Json);
}

void VA_ComboGraphJson::CopyToClipboard(const UVA_GraphAsset& Asset)
{
	FPlatformApplicationMisc::ClipboardCopy(*ExportGraph(Asset));
}

bool VA_ComboGraphJson::PasteFromClipboard(UVA_GraphAsset& Asset)
{
	FString Json;
	FPlatformApplicationMisc::ClipboardPaste(Json);
	return ImportWithReport(Asset, Json);
}

#undef LOCTEXT_NAMESPACE
