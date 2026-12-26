// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_BuildSystem_GenerateSettings.h"
#include "Malterlib_BuildSystem_Find.h"

namespace NMib::NBuildSystem
{
	enum EGeneratedFileFlag
	{
		EGeneratedFileFlag_None                = 0
		, EGeneratedFileFlag_NoDateCheck       = DMibBit(1)
		, EGeneratedFileFlag_KeepGeneratedFile = DMibBit(2)
		, EGeneratedFileFlag_Symlink           = DMibBit(3)
		, EGeneratedFileFlag_ByDigest          = DMibBit(4)
		, EGeneratedFileFlag_Repositories      = DMibBit(5) // Written by the update of the repositories
	};

	struct CGeneratorArchiveState
	{
		struct CProcessedFile
		{
			CProcessedFile();

			DMibReturnsPart() inline_always NStr::CStr const &f_GetFileName() const;
			template <typename tf_CStream>
			void f_Feed(tf_CStream &_Stream) const;
			template <typename tf_CStream>
			void f_Consume(tf_CStream &_Stream);

			bool f_FileChanged(NAtomic::TCAtomic<bool> &o_bChanged, NStr::CStr const &_OutputDirectory, CBuildSystem const &_BuildSystem);
			bool f_IsRepositoriesFile(NStr::CStr const &_FileName) const;

			NContainer::TCSet<NStr::CStr> m_Workspaces;
			NTime::CTime m_WriteTime;
			NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256> m_pDigest;
			EGeneratedFileFlag m_Flags = EGeneratedFileFlag_None;
		};

		CGeneratorArchiveState();

		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_FileVersion = 0x124;
		static constexpr uint32 mc_FileVersion_OldestReader = 0x123;
		static constexpr uint32 mc_FileVersion_PerforceRegistry = 0x124; // First archive version that stores Perforce registry settings.
		static constexpr uint32 mc_FileVersion_GeneratedFilesLast = 0x122;

		NContainer::TCMap<NStr::CStr, CProcessedFile> m_ExeFile;
		NContainer::TCMap<NStr::CStr, CProcessedFile> m_SourceFiles;
		NContainer::TCMap<NStr::CStr, CProcessedFile> m_ReferencedFiles;
		NContainer::TCMap<NStr::CStr, CProcessedFile> m_GeneratedFiles;
		NContainer::TCMap<CFindOptions, NContainer::TCVector<NFile::CFile::CFoundFile>> m_SourceSearches;
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_Environment;
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_PerforceRegistry; // Used Perforce registry settings and their values, keyed by setting name.
		NContainer::TCMap<NStr::CStr, uint32> m_NumWorkspaceTargets;
		EGenerationFlag m_GenerationFlags = EGenerationFlag_None;
	};
}

#include "Malterlib_BuildSystem_GeneratorState.hpp"
