// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_TrustedRoots.h"

#include <Mib/Cryptography/Certificate>
#include <Mib/File/ExeFS>
#include <Mib/File/VirtualFSs/MalterlibFS>

namespace NMib::NBuildSystem
{
	namespace
	{
		constexpr CStr const &gc_CertificateBegin = gc_Str<"-----BEGIN CERTIFICATE-----">.m_Str;
		constexpr CStr const &gc_CertificateEnd = gc_Str<"-----END CERTIFICATE-----">.m_Str;

		// The decoder stops after one certificate. Split the PEM blocks first and reject unexpected text between them.
		TCVector<CByteVector> fg_ParseCertificates(CStr const &_Text, CStr const &_Source)
		{
			auto fError = [&]
				{
					DMibError("{} must contain only PEM certificates"_f << _Source);
				}
			;

			if (_Text.f_Find("\r") >= 0)
				fError(); // f_SplitLine treats a bare carriage return as a line break.

			TCVector<CByteVector> Certificates;
			CStr Certificate;
			CStr Text = _Text.f_TrimRight("\n");
			if (Text)
			{
				for (auto const &Line : Text.f_SplitLine<false>())
				{
					if (Certificate.f_IsEmpty() != (Line == gc_CertificateBegin))
						fError();
					Certificate += Line + "\n";

					if (Line == gc_CertificateEnd)
					{
						Certificates.f_InsertLast(CByteVector((uint8 const *)Certificate.f_GetStr(), Certificate.f_GetLen()));
						Certificate.f_Clear();
					}
					else if (Line != gc_CertificateBegin)
					{
						for (umint iChar = 0; iChar < umint(Line.f_GetLen()); ++iChar)
						{
							if (!fg_CharIsAnsiAlphabetical(Line[iChar]) && !fg_CharIsNumber(Line[iChar]) && Line[iChar] != '+' && Line[iChar] != '/' && Line[iChar] != '=')
								fError();
						}
					}
				}
			}
			if (Certificate)
				fError();

			// An empty timestamp root list would select the system trust store.
			if (Certificates.f_IsEmpty())
				DMibError("{} is empty"_f << _Source);

			return Certificates;
		}

		CTrustedRootFile fg_ReadRootFile(ETrustedRoot _Type, ICFileSystemInterface &_FileSystem, CStr const &_File, bool _bEmbedded)
		{
			auto Data = _FileSystem.f_ReadFile(_File);
			if (Data.f_Contains(uint8(0)) >= 0)
				DMibError("'{}' must contain only PEM certificates"_f << _File); // A null byte could hide trailing data.

			CStr Text = CStr((ch8 const *)Data.f_GetArray(), Data.f_GetLen()).f_Replace("\r\n", "\n");
			auto Certificates = fg_ParseCertificates(Text, "'{}'"_f << _File);
			if (Certificates.f_GetLen() != 1)
				DMibError("'{}' has {} certificates instead of one"_f << _File << Certificates.f_GetLen());

			try
			{
				CCertificate::fs_GetCertificateFingerprint(Certificates[0]);
			}
			catch (CException const &_Exception)
			{
				DMibError("'{}' has an invalid certificate: {}"_f << _File << _Exception);
			}

			return {.m_Type = _Type, .m_Path = _bEmbedded ? CStr() : _File, .m_Name = CFile::fs_GetFile(_File), .m_Certificate = fg_Move(Certificates[0])};
		}

		void fg_AddRootFiles(TCVector<CTrustedRootFile> &o_Roots, ICFileSystemInterface &_FileSystem, CStr const &_Directory, TCVector<ETrustedRoot> const &_Types, bool _bEmbedded)
		{
			for (auto Type : _Types)
			{
				CStr Name = Type == ETrustedRoot::mc_Release ? "Signature" : Type == ETrustedRoot::mc_PostQuantum ? "PostQuantum" : "Timestamp";
				CStr Directory = _Directory / Name;
				if (!_FileSystem.f_FileExists(Directory, EFileAttrib_Directory))
					continue;

				// ExeFS can miss names with multiple dots when matching *.crt. The build already selects the embedded files.
				TCVector<CStr> Files = _FileSystem.f_FindFiles(Directory / (_bEmbedded ? "*" : "*.crt"), EFileAttrib_File);
				Files.f_Sort();

				for (auto const &File : Files)
				{
					// On Windows a short name can match *.crt even when the long name ends in .crt-old.
					if (!_bEmbedded && !File.f_EndsWithNoCase(".crt"))
						continue;

					o_Roots.f_InsertLast(fg_ReadRootFile(Type, _FileSystem, File, _bEmbedded));
				}
			}
		}
	}

	// Each file has one PEM certificate
	CTrustedRoots CTrustedRoots::fs_FromFiles(TCVector<CStr> const &_Release, TCVector<CStr> const &_PostQuantum, TCVector<CStr> const &_Timestamp)
	{
		CFileSystemInterface_Disk Disk;
		auto fRead = [&](ETrustedRoot _Type, TCVector<CStr> const &_Files)
			{
				TCVector<CByteVector> Certificates;
				for (auto const &File : _Files)
					Certificates.f_InsertLast(fg_ReadRootFile(_Type, Disk, File, false).m_Certificate);

				return Certificates;
			}
		;

		CTrustedRoots Roots;
		Roots.m_Release = fRead(ETrustedRoot::mc_Release, _Release);
		Roots.m_PostQuantum = fRead(ETrustedRoot::mc_PostQuantum, _PostQuantum);
		Roots.m_Timestamp = fRead(ETrustedRoot::mc_Timestamp, _Timestamp);

		return Roots;
	}

	// Combine embedded and user signing roots. Call f_CheckNotEmpty before verifying a signed manifest.
	CTrustedRoots CTrustedRoots::fs_ForRepositories()
	{
		CTrustedRoots Roots;
		for (auto &File : fg_GetTrustedRootFiles())
		{
			switch (File.m_Type)
			{
			case ETrustedRoot::mc_Release: Roots.m_Release.f_InsertLast(fg_Move(File.m_Certificate)); break;
			case ETrustedRoot::mc_PostQuantum: Roots.m_PostQuantum.f_InsertLast(fg_Move(File.m_Certificate)); break;
			case ETrustedRoot::mc_Timestamp: Roots.m_Timestamp.f_InsertLast(fg_Move(File.m_Certificate)); break;
			}
		}

		return Roots;
	}

	void CTrustedRoots::f_CheckNotEmpty() const
	{
		if (m_Release.f_IsEmpty() || m_PostQuantum.f_IsEmpty())
			DMibError("Both classical and post-quantum signing roots are required. Run mib list-trusted-roots");

		// An empty list would select the system trust store.
		if (m_Timestamp.f_IsEmpty())
			DMibError("MTool has no trusted timestamp roots. Run mib list-trusted-roots");
	}

	// Tests set MalterlibUserDirectory to isolate trust settings and installed tools.
	CStr fg_GetMalterlibUserDirectory()
	{
		CStr Directory = fg_GetSys()->f_GetEnvironmentVariable("MalterlibUserDirectory");
		if (Directory)
			return Directory;

		return CFile::fs_GetUserHomeDirectory() / ".Malterlib";
	}

	// Only the executable supplies timestamp roots.
	TCVector<CTrustedRootFile> fg_GetTrustedRootFiles()
	{
		TCVector<CTrustedRootFile> Roots;

		CExeFS ExeFS;
		if (fg_OpenExeFS(ExeFS))
		{
			CFileSystemInterface_VirtualFS Embedded(ExeFS.m_FileSystem);
			fg_AddRootFiles(Roots, Embedded, "TrustedRoots", {ETrustedRoot::mc_Release, ETrustedRoot::mc_PostQuantum, ETrustedRoot::mc_Timestamp}, true);
		}

		CFileSystemInterface_Disk Disk;
		fg_AddRootFiles(Roots, Disk, fg_GetMalterlibUserDirectory() / "TrustedRoots", {ETrustedRoot::mc_Release, ETrustedRoot::mc_PostQuantum}, false);

		return Roots;
	}

	// Callers hash the returned PEM text, which uses LF line endings and ends with exactly one LF.
	CByteVector fg_ReadCertificateFile(CStr const &_File)
	{
		CFileSystemInterface_Disk Disk;

		return fg_ReadRootFile(ETrustedRoot::mc_Release, Disk, _File, false).m_Certificate;
	}
}
