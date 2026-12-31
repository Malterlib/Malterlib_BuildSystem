// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_SignaturePolicy.h"

namespace NMib::NBuildSystem
{
	namespace
	{
		// Resolve _Path relative to _Directory without consulting the file system. Return an empty string for invalid paths or paths outside the repository.
		CStr fg_ResolvePath(CStr const &_Directory, CStr const &_Path)
		{
			if (_Path.f_IsEmpty() || _Path.f_StartsWith("/") || _Path.f_EndsWith("/") || _Path.f_FindChars("\\:") >= 0)
				return {};

			TCVector<CStr> Parts;
			for (auto const &Part : (_Directory / _Path).f_Split("/"))
			{
				if (Part.f_IsEmpty() || Part == ".")
					continue;

				if (Part != "..")
					Parts.f_InsertLast(Part);
				else if (Parts.f_IsEmpty())
					return {};
				else
					Parts.f_Remove(Parts.f_GetLen() - 1);
			}

			return CStr::fs_Join(Parts, "/");
		}

		// Match both the repository-relative path and the file name, as in mib check-license.
		bool fg_MatchesWildcards(CStr const &_Path, TCVector<CStr> const &_Wildcards)
		{
			CStr const Name = CFile::fs_GetFile(_Path);
			for (auto const &Wildcard : _Wildcards)
			{
				for (auto const *pText : {&_Path, &Name})
				{
					if (fg_StrMatchWildcard(pText->f_GetStr(), Wildcard.f_GetStr()) == EMatchWildcardResult_WholeStringMatchedAndPatternExhausted)
						return true;
				}
			}

			return false;
		}

		void fg_CheckRepositoryPath(CStr const &_Path, CStr const &_Description)
		{
			CStr Directory = _Path;
			Directory = fg_GetStrSep(Directory, "/");
			if (_Path.f_IsEmpty() || fg_ResolvePath({}, _Path) != _Path || Directory.f_CmpNoCase(".git") == 0 || Directory.f_CmpNoCase(".certificates") == 0)
				DMibError("'{}' is invalid for {} in Repository.SignatureVerification"_f << _Path << _Description);
		}

		void fg_CheckRootFile(CStr const &_Path, CStr const &_Description)
		{
			fg_CheckRepositoryPath(_Path, _Description);
			if (_Path.f_FindChar('/') >= 0)
				DMibError("'{}' is invalid for {} in Repository.SignatureVerification. Use a file at the repository root"_f << _Path << _Description);
		}
	}

	CSignaturePolicy CSignaturePolicy::fs_FromString(CStr const &_String)
	{
		CEJsonSorted const Json = CEJsonSorted::fs_FromString(_String); // Const access rejects missing members.

		CSignaturePolicy Policy;
		Policy.m_Repository = Json["Repository"].f_String();
		Policy.m_Include = Json["Include"].f_StringArray();
		Policy.m_Exclude = Json["Exclude"].f_StringArray();
		for (auto const &Alias : Json["Aliases"].f_Object())
			Policy.m_Aliases[Alias.f_Name()] = Alias.f_Value().f_String();
		Policy.m_SignatureSuffix = Json["SignatureSuffix"].f_String();
		Policy.m_bRequireTimestamp = Json["RequireTimestamp"].f_Boolean();

		// Reject unknown fields so an older verifier cannot silently discard a policy requirement.
		if (CEJsonSorted::fs_FromString(Policy.f_ToString()) != Json)
			DMibError("This version of MTool does not recognize all fields in the signature policy");
		Policy.f_Check();

		return Policy;
	}

	// Return the repository-relative target, or an empty string if the target is invalid or escapes the repository.
	CStr CSignaturePolicy::fs_ResolveAlias(CStr const &_Path, CStr const &_Target)
	{
		return fg_ResolvePath(CFile::fs_GetPath(_Path), _Target);
	}

	CStr CSignaturePolicy::f_ToString() const
	{
		CEJsonSorted Json(EJsonType_Object);
		Json["Repository"] = m_Repository;
		Json["Include"] = m_Include;
		Json["Exclude"] = m_Exclude;
		auto &Aliases = Json["Aliases"] = EJsonType_Object;
		for (auto const &Alias : m_Aliases.f_Entries())
			Aliases[Alias.f_Key()] = Alias.f_Value();
		Json["SignatureSuffix"] = m_SignatureSuffix;
		Json["RequireTimestamp"] = m_bRequireTimestamp;

		return Json.f_ToString();
	}

	void CSignaturePolicy::f_Check() const
	{
		if (m_Repository.f_IsEmpty())
			DMibError("The signature policy must name its repository");

		if (m_SignatureSuffix.f_IsEmpty() || m_SignatureSuffix.f_FindChars("/\\:") >= 0)
			DMibError("'{}' is invalid for SignatureSuffix. Use a nonempty suffix without path separators or colons"_f << m_SignatureSuffix);

		for (auto const &Alias : m_Aliases.f_Entries())
		{
			fg_CheckRepositoryPath(Alias.f_Key(), "the path of an alias");

			CStr Target = fs_ResolveAlias(Alias.f_Key(), Alias.f_Value());
			if (Target.f_IsEmpty())
				DMibError("Alias '{}' has invalid target '{}'. Use a relative path within the repository"_f << Alias.f_Key() << Alias.f_Value());
			fg_CheckRepositoryPath(Target, "the target of an alias");
		}
	}

	bool CSignaturePolicy::f_NeedsSignature(CStr const &_Path) const
	{
		return fg_MatchesWildcards(_Path, m_Include) && !fg_MatchesWildcards(_Path, m_Exclude);
	}

	CSignatureVerificationConfig CSignatureVerificationConfig::fs_FromJson(CEJsonSorted const &_Json, CStr const &_Repository)
	{
		CSignatureVerificationConfig Config;
		Config.m_Policy.m_Repository = _Repository;
		Config.m_Policy.m_Include = _Json["Include"].f_StringArray();
		Config.m_Policy.m_Exclude = _Json["Exclude"].f_StringArray();
		for (auto const &Alias : _Json["Aliases"].f_Array())
		{
			if (!Config.m_Policy.m_Aliases(Alias["Path"].f_String(), Alias["Target"].f_String()).f_WasCreated())
				DMibError("Duplicate alias '{}' in Repository.SignatureVerification"_f << Alias["Path"].f_String());
		}
		Config.m_Policy.m_SignatureSuffix = _Json["SignatureSuffix"].f_String();
		Config.m_Policy.m_bRequireTimestamp = _Json["RequireTimestamp"].f_Boolean();
		Config.m_Policy.f_Check();

		Config.m_ManifestPath = _Json["ManifestPath"].f_String();
		Config.m_ProposedManifestPath = _Json["ProposedManifestPath"].f_String();
		fg_CheckRootFile(Config.m_ManifestPath, "ManifestPath");
		fg_CheckRootFile(Config.m_ProposedManifestPath, "ProposedManifestPath");
		if (Config.m_ManifestPath.f_CmpNoCase(Config.m_ProposedManifestPath) == 0)
			DMibError("ManifestPath and ProposedManifestPath in Repository.SignatureVerification must name different files");

		return Config;
	}

	// Return true only when the file is created or replaced.
	bool fg_WriteFileIfChanged(CStr const &_File, CStr const &_Contents)
	{
		// Refuse to replace a directory or follow a symbolic link. Even comparing through a link could read outside the repository.
		if (CFile::fs_FileExists(_File, EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link))
		{
			auto Attributes = CFile::fs_GetAttributesOnLink(_File);
			if ((Attributes & EFileAttrib_Link) || !(Attributes & EFileAttrib_File))
				DMibError("'{}' must be a regular file"_f << _File);

			if (CFile::fs_ReadStringFromFile(_File, true) == _Contents)
				return false;
		}

		CStr TemporaryFile = "{}~{}.TMP"_f << _File << fg_FastRandomID();
		auto CleanupTemporary = g_OnScopeExit / [&]
			{
				if (CFile::fs_FileExists(TemporaryFile))
					CFile::fs_DeleteFile(TemporaryFile);
			}
		;
		CFile::fs_CreateDirectory(CFile::fs_GetPath(_File));
		CFile::fs_WriteStringToFile(TemporaryFile, _Contents, false);
		CFile::fs_AtomicReplaceFile(TemporaryFile, _File);

		return true;
	}

	bool fg_WriteProposedSignaturePolicy(CStr const &_RepositoryDirectory, CSignatureVerificationConfig const &_Config)
	{
		return fg_WriteFileIfChanged(_RepositoryDirectory / _Config.m_ProposedManifestPath, _Config.m_Policy.f_ToString());
	}
}
