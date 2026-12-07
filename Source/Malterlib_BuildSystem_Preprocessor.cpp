// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem_Preprocessor.h"
#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_Condition.h"

namespace NMib::NBuildSystem
{
	CBuildSystemPreprocessor::CBuildSystemPreprocessor
		(
			CBuildSystemRegistry &_ResultRegistry
			, TCMap<CStr, TCSharedPointer<CHashDigest_SHA256>> &_SourceFiles
			, CFindCache const &_FindCache
			, CBuildSystemPreprocessorValues const &_Values
			, CStringCache &_StringCache
			, TCVector<CBuildSystemPreprocessorDecision> *o_pDecisions
		)
		: mp_ResultRegistry(_ResultRegistry)
		, mp_SourceFiles(_SourceFiles)
		, mp_FindCache(_FindCache)
		, mp_StringCache(_StringCache)
		, mp_Values(_Values)
		, mp_pDecisions(o_pDecisions)
	{
	}

	void CBuildSystemPreprocessor::fsp_ThrowError(CBuildSystemRegistry const &_Registry, CStr const &_Error)
	{
		DMibError(NStr::CStr::CFormat("{} {}") << _Registry.f_GetValueOrKeyLocation() << _Error);
	}

	void CBuildSystemPreprocessor::fp_FindFilesRecursive(CBuildSystemRegistry &_Registry, TCVector<CStr> &o_Files, CStr const &_Path, CStr const &_ToFind)
	{
		CStr PrePath = _Path;
		CStr ToFind = _ToFind;
		while (!ToFind.f_IsEmpty())
		{
			CStr Path = fg_GetStrSepNoTrim(ToFind, "/");
			CStr FullPath;
			if (PrePath.f_IsEmpty() && Path.f_IsEmpty())
				FullPath = "/";
			else
				FullPath = CFile::fs_AppendPath(PrePath, Path);
			if (Path.f_FindChars("*?") >= 0)
			{
				if (ToFind.f_IsEmpty())
				{
					// We are looking for files
					CFindOptions FindOptions(FullPath, EFileAttrib_File);
					auto Files = mp_FindCache.f_FindFiles(FindOptions, true);
					for (auto &File : Files)
						o_Files.f_Insert(File.m_Path);
				}
				else
				{
					// We are looking for directories
					CFindOptions FindOptions(FullPath, EFileAttrib_Directory);
					auto Files = mp_FindCache.f_FindFiles(FindOptions, true);
					for (auto &File : Files)
						fp_FindFilesRecursive(_Registry, o_Files, File.m_Path, ToFind);
				}
				return;
			}
			else if (ToFind.f_IsEmpty())
			{
				if (CFile::fs_FileExists(FullPath, EFileAttrib_File))
				{
					mp_FindCache.f_AddSourceFile(FullPath, nullptr);
					o_Files.f_Insert(FullPath);
				}
			}
			PrePath = FullPath;
		}
	}

	void CBuildSystemPreprocessor::fp_HandleIncludes(CBuildSystemRegistry &_RootRegistry, CStr const &_Path, TCVector<CError> &o_Errors)
	{
		_RootRegistry.f_TransformFunc
			(
				[&](CBuildSystemRegistry &_Registry)
				{
					auto &Name = _Registry.f_GetName();

					if (!Name.f_IsValue())
						return;

					auto &NameValue = Name.f_Value();

					if (!NameValue.f_IsIdentifier())
						return;

					CFilePosition Position = _Registry;
					auto &Identifier = NameValue.f_Identifier();

					if (!Identifier.f_IsNameConstantString())
						return;

					if (Identifier.m_EntityType != EEntityType_Invalid || !Identifier.m_bEmptyPropertyType)
						return;

					auto &IdentifierName = Identifier.f_NameConstantString();

					bool bInclude = IdentifierName == gc_ConstString_Include.m_String;
					bool bImport = IdentifierName == gc_ConstString_Import.m_String && _Registry.f_GetThisValue().m_Value.f_IsValid();
					if (!bInclude && !bImport)
						return;

					bool bDoInclude = true;
					if (_Registry.f_HasChildren())
					{
						CCondition Condition;
						for (auto iChild = _Registry.f_GetChildIterator(); iChild; ++iChild)
							CCondition::fs_ParseCondition(*iChild, Condition);

						bDoInclude = Condition.f_SimpleEval
							(
								[&](CStr const &_Name) -> TCOptional<CStr>
								{
									if (auto *pUnresolvable = mp_Values.m_Unresolvable.f_FindEqual(_Name))
									{
										CBuildSystem::fs_ThrowError
											(
												CFilePosition(_Registry)
												, "'{}' has an unsupported assignment for this {} condition. "
												"In user settings, assign a string, number or boolean literal directly and unconditionally."_f
												<< _Name
												<< (bImport ? "Import" : "Include")
												, TCVector<CBuildSystemError>{{CBuildSystemUniquePositions(*pUnresolvable, "User setting"), "Assigned here"}}
											)
										;
									}

									if (auto *pValue = mp_Values.m_Values.f_FindEqual(_Name))
										return *pValue;

									return {};
								}
							)
						;

						if (mp_pDecisions)
						{
							auto &FileValue = _Registry.f_GetThisValue().m_Value;

							mp_pDecisions->f_Insert
								(
									CBuildSystemPreprocessorDecision
									{
										.m_Condition = fg_Move(Condition)
										, .m_Position = _Registry
										, .m_File = FileValue.f_IsConstantString() ? FileValue.f_ConstantString() : CStr("{}"_f << FileValue)
										, .m_bImport = bImport
										, .m_bIncluded = bDoInclude
									}
								)
							;
						}
					}
					auto pParent = _Registry.f_GetParent();

					if (pParent->f_GetParent() && bImport)
						fsp_ThrowError(_Registry, "You can only import at root scope");

					if (bDoInclude)
					{
						if (!_Registry.f_GetThisValue().m_Value.f_IsConstantString())
							fsp_ThrowError(_Registry, "Import should be a constant string value");

						CStr File = _Registry.f_GetThisValue().m_Value.f_ConstantString();
						CStr FullPath = CFile::fs_GetExpandedPath(File, _Path);

						TCVector<CStr> Files;

						if (FullPath.f_FindChars("*?") >= 0)
						{
							// Wildcard search
							fp_FindFilesRecursive(_Registry, Files, CStr(), FullPath);

							if (Files.f_IsEmpty())
							{
								if (bInclude)
									o_Errors.f_Insert(CError{&_Registry, CStr::CFormat("No files found for included pattern '{}'") << FullPath});
								else
									o_Errors.f_Insert(CError{&_Registry, CStr::CFormat("No files found for imported pattern '{}'") << FullPath});
								return;
							}
						}
						else
						{
							if (!CFile::fs_FileExists(FullPath, EFileAttrib_File))
							{
								if (bInclude)
									o_Errors.f_Insert(CError{&_Registry, CStr::CFormat("Include file '{}' does not exist") << FullPath});
								else
									o_Errors.f_Insert(CError{&_Registry, CStr::CFormat("Import file '{}' does not exist") << FullPath});

								return;
							}
							Files.f_Insert(FullPath);
						}

						auto fAddFile = [&](CStr const &_File)
							{
								auto SourceFile = mp_SourceFiles(_File);
								if (bImport && !SourceFile.f_WasCreated())
								{
									// Already imported
									return;
								}

								CStr FileData = CFile::fs_ReadStringFromFile(CStr(_File), true);
								CStr Path = CFile::fs_GetPath(_File);
								CBuildSystemRegistry IncludedRegistry;
								CBuildSystemRegistryParseContext Context(mp_StringCache);
								IncludedRegistry.f_ParseStrWithContext(Context, FileData, _File);

								fp_HandleIncludes(IncludedRegistry, Path, o_Errors);

								auto pPrevious = &_Registry;
								for (auto iChild = IncludedRegistry.f_GetChildIterator(); iChild;)
								{
									auto pChild = iChild.f_GetCurrent();
									++iChild;
									pParent->f_MoveChild(pChild, pPrevious);
									pPrevious = pChild;
								}
							}
						;

						for (auto &File : Files)
							fAddFile(File);
					}

					pParent->f_DeleteChild(&_Registry);
				}
			)
		;
	}

	void CBuildSystemPreprocessor::f_ReadFile(CStr const &_Path)
	{
		mp_FileLocation = CFile::fs_GetExpandedPath(_Path);
		mp_SourceFiles[mp_FileLocation];
		if (!CFile::fs_FileExists(mp_FileLocation, EFileAttrib_File))
			DError(CStr(CStr::CFormat("Input file '{}' does not exist") << mp_FileLocation));
		CStr FileData = CFile::fs_ReadStringFromFile(CStr(mp_FileLocation), true);
		CStr Path = CFile::fs_GetPath(mp_FileLocation);

		CBuildSystemRegistry TempRegistry;
		CBuildSystemRegistryParseContext Context(mp_StringCache);
		TempRegistry.f_ParseStrWithContext(Context, FileData, mp_FileLocation);

		CBuildSystemRegistry *pPrevious = nullptr;
		for (auto iChild = mp_ResultRegistry.f_GetChildIterator(); iChild; ++iChild)
			pPrevious = iChild;

		for (auto iChild = TempRegistry.f_GetChildIterator(); iChild;)
		{
			auto pChild = iChild.f_GetCurrent();
			++iChild;
			mp_ResultRegistry.f_MoveChild(pChild, pPrevious);
			pPrevious = pChild;
		}

		TCVector<CError> Errors;
		fp_HandleIncludes(mp_ResultRegistry, Path, Errors);
		if (!Errors.f_IsEmpty())
			fsp_ThrowError(*Errors.f_GetFirst().m_pRootRegistry, Errors.f_GetFirst().m_Error);
	}

	CStr const &CBuildSystemPreprocessor::f_GetFileLocation()
	{
		return mp_FileLocation;
	}
}
