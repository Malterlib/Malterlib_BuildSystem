# CLAUDE.md - BuildSystem Module

This file provides guidance to Claude Code (claude.ai/code) when working with the Malterlib BuildSystem module.

## Module Overview

The BuildSystem module is the core of Malterlib's custom build system (mib/MTool). It provides a sophisticated build configuration DSL, cross-platform project generation, and repository management capabilities. The module implements parsing, evaluation, and generation of build configurations across multiple platforms (macOS, Windows, Linux) and IDEs (Xcode, Visual Studio).

## Architecture

### Core Components

#### Build System DSL
The build system uses a custom Domain-Specific Language (DSL) for describing build configurations:
- **File Types**:
  - `.MBuildSystem` - Root build system configuration
  - `.MHeader` - Module header files defining targets and properties
  - `.MTarget` - Target definitions
  - `.MConfig` - Configuration files
  - `.MSettings` - Settings files
  - `.MRepo` - Repository configuration

#### Main Classes
- `CBuildSystem` - Main build system orchestrator
- `CTarget` - Build target representation
- `CWorkspace` - Workspace (collection of targets) management
- `CProperty` - Property management and evaluation
- `CEntity` - Base class for build entities
- `CGenerator` - Base class for platform-specific generators
- `CGeneratorState` - Generation state management
- `CRegistry` - Build system registry for properties and settings

### Directory Structure

```
BuildSystem/
├── Include/Mib/BuildSystem/     # Public API headers
│   ├── BuildSystem               # Main build system API
│   ├── BuildSystemDependency     # Dependency management
│   ├── BuildSystemPreprocessor  # Preprocessor functionality
│   └── Registry                  # Registry API
├── Source/                       # Implementation
│   ├── Generators/               # Platform-specific generators
│   │   ├── VisualStudio/        # Visual Studio project generation
│   │   └── Xcode/               # Xcode project generation
│   ├── Malterlib_BuildSystem_*.cpp/h  # Core implementation files
│   └── Various subsystems (Parse, Evaluate, Generate, etc.)
├── Test/                         # Unit tests
└── TestFiles/                    # Test configuration files
```

## DSL Syntax Reference

### Entity Types
Entities are prefixed with special characters:
- `%` - Declares an entity (Target, Group, File, Dependency, etc.)
- `*` - Declares configuration tuple (Configuration, Platform, Architecture)
- No prefix - Property assignment

### Property Types
Properties support various types and modifiers based on EJSON:
- Basic types: `bool`, `string`, `int`, `float`
- Arrays: `[string]`, `[int]`, `[bool]`, etc.
- Maps/Objects: `{string: string}`, `{string: any}`
- Optional: `?` suffix (e.g., `bool?`)
- Functions: `function(parameters) return_type`
- Custom types: Defined with `Type` declarations
- Any type: `any` for dynamic values

#### Property Assignment and Default Values
- `Key "Value"` - Direct assignment, overwrites any previous value
- `Key: type = "Default"` - Sets a default value that only applies if the property remains undefined after all other processing
- `+=` - Prepends to existing value (if a property has `+=`, any default value set with `=` is ignored)
- `=+` - Appends to existing value (if a property has `=+`, any default value set with `=` is ignored)

### Conditions
Conditions filter when properties or entities apply:
```
Property
{
    OptimizationLevel "O3"
    {
        !!Configuration "Release"    // Double !! means condition
    }
}
```

Common condition operators:
- `!!` - Condition prefix
- `!` - NOT operator
- `&` - AND operator
- `|` - OR operator

### Code Examples Following Standards

#### Target Definition
```malterlib-build
%Target "Lib_Malterlib_BuildSystem"
{
	Target
	{
		Name "Lib_Malterlib_BuildSystem"
		Type "StaticLibrary"
	}

	Property
	{
		MalterlibNoShortcuts false
	}

	Compile
	{
		!!CompileDialect "C"
		PrefixHeader "Source/Malterlib_BuildSystem.h"->MakeAbsolute()
		{
			|
			{
				Compile.Type "C++"
				!GeneratorFamily "VisualStudio"
			}
		}
	}

	%Group "BuildSystem"
	{
		%Group "Include"
		{
			Compile.Type "C++"
			%File "Include/Mib/BuildSystem/^*"
		}
		%File "Source/^*"
	}

	%Dependency "Lib_Malterlib_Core"
}
```

#### Workspace Definition
```malterlib-build
%Workspace "BuildSystem"
{
	Workspace
	{
		Name "BuildSystem"
	}

	%Target "Lib_Malterlib_BuildSystem"
	%Target "Test_Malterlib_BuildSystem"
	{
		!!MalterlibEnableInternalTests true
	}
}
```

#### Property Declaration with Types
```malterlib-build
Property
{
	MalterlibBuildSystemEmbedCMake: bool?
	BuildOutputDirectory: string = "/opt/Deploy"
	IncludePaths: [string] = []
	CompilerFlags: [string] = ["-Wall", "-Werror"]  // Default only used if CompilerFlags is undefined
}

Property
{
	!!Configuration "Debug"
	CompilerFlags =+ ["-g", "-O0"]  // This appends, so default ["-Wall", "-Werror"] won't apply
}
```

#### User Settings
A property a user can set is documented by a `// User(Section)=Default: Description` comment, and generation adds it,
commented out, to `BuildSystem/Default/UserSettings.MSettings`. The comment ends the declaration's line, or starts the
comment lines directly above the declaration, its description running on through them:
```malterlib-build
Property
{
	MalterlibAllSchemes: bool = false // User(Build System)=true: Generate schemes for all targets
	// User(Linking)=true: Discard the load command for a framework or library that no surviving
	// symbol references
	MalterlibDeadStripDylibs: bool = false
}
```
The lines after a declaration document what follows it.

- `MalterlibStrictUserSettings true` in `UserSettings.MSettings` makes every command fail, naming each one, when that file
  sets a property at its root that the build system doesn't declare. It is checked once nothing is left to update, since a repository that
  isn't cloned yet can declare a setting.
- `MalterlibDisableGlobalUserSettings=true` in the environment leaves out the global `UserSettingGlobalV2.MSettings` in the
  home directory: it is neither read nor written, and `BuildSystem/UserSettingGlobal.MSettings` doesn't link to it. The home
  directory on macOS doesn't come from `HOME`, so tests that read user settings set it.

### Import and Include Conditions
The preprocessor expands `Import` and `Include` in the main build system and user settings before evaluation. Conditions
in the global settings file can read generator values such as `GeneratorFamily` and the generation environment. The
local settings file also sees global settings, and the main build system sees both. Preprocessing collects plain,
unconditional assignments of string, number or boolean literals to root-level `Property` keys after reading the global
settings file in full and again after reading the local settings file in full. Each read uses the same condition values
throughout its imports and includes, so an assignment in one import is unavailable to conditions in a later import
in the same read.

With `--use-cached-environment`, generation reads `Environment.json` in the output directory. It applies entries from
`OverrideEnvironment.json` in that directory over the cached or current environment. Both files require a JSON object
with string values, such as `"EnableExample": "true"`.
`MalterlibDisableGlobalUserSettings` comes from the current environment in either case.

Generator values take precedence over the generation environment, set variables in that environment over user settings,
and local assignments over global ones. An environment value of `undefined` counts as unset, so a user setting can
supply the value.
The environment sentinel `3FFADB4E-9D9D-4CD7-8FA8-539C6ABF79BA` supplies the literal string `undefined`. An unconditional
`undefined` assignment in user settings clears an earlier setting.

A property with no value at this stage compares as an empty string. Write the condition so an empty string gives the
same result as the declared default. At the root of a directive's condition block, use `!!X true` for a boolean that
defaults to `false` or `!X false` for one that defaults to `true`.

Preprocessor comparisons look up the left-hand property by its bare name. For `!!Compile.X true`, preprocessing reads `X`,
the per-configuration check reads `Property.X`, and an ordinary build condition reads `Compile.X`. Comparisons use
text. The right operand must be a string, number or boolean literal for equality or inequality, or a string literal
for ordering. Syntax is checked in every branch before evaluation. Short-circuiting with `|` or `&` skips the lookups
and operand checks made during evaluation, so a non-literal `Y` in `X == Y` causes an error only if reached.

For example, a project can make `Example.MHeader` conditional on a setting named `EnableExample`. Set
`EnableExample true` in a root `Property` block in that project's `UserSettings.MSettings` to enable the import.

```malterlib-build
Import "Example.MHeader"
{
	!!EnableExample true
}
```

- During preprocessing, if a condition reaches an unsupported user settings assignment such as an append or prepend,
  the error points to the assignment.
- Files loaded by `%Import` use the final preprocessing values, including any collected user settings, for their
  `Import` and `Include` conditions.
- After expanding `%Import`, generation rechecks only the decisions from the main build system and user settings,
  including files reached from them through ordinary `Import` and `Include`. It repeats the preprocessor's text
  comparisons with each configuration's root properties and fails if the whole condition changes whether the
  directive is selected.
- During evaluation, configuration tuples set root properties such as `Configuration`, overriding the other sources.
  A condition that selects a file for `Debug` and skips it for `Release` fails the check when generating both.

### Built-in Functions

The DSL provides numerous built-in functions for path manipulation, string operations, and more:

#### Path Functions
- `MakeAbsolute(path)` - Convert to absolute path
- `MakeRelative(path, base)` - Convert to relative path
- `GetFile(path)` - Extract filename from path
- `GetPath(path)` - Extract directory from path
- `GetExtension(path)` - Extract file extension
- `GetFileNoExt(path)` - Get filename without extension
- `GetDrive(path)` - Get drive letter (Windows)
- `AppendPath(path, ...)` - Append path components
- `IsAbsolute(path)` - Check if path is absolute
- `WindowsPath(path)` - Convert to Windows path format
- `UnixPath(path)` - Convert to Unix path format
- `NativePath(path)` - Convert to native OS path format
- `ShortenPath(path)` - Shorten long paths (Windows)
- `RelativeBase(path)` - Get path relative to build system base
- `GetLastPaths(path, n)` - Get last n path components
- `RemoveStartPaths(path, n)` - Remove first n path components

#### String Functions
- `ToString(...)` - Convert values to string
- `ToStringCompact(...)` - Convert to compact string
- `EJsonToString(value, indent?)` - Convert to EJSON string
- `JsonToString(value, indent?)` - Convert to JSON string
- `ParseEJson(string, filename?)` - Parse EJSON string
- `ParseJson(string, filename?)` - Parse JSON string
- `Split(source, splitBy)` - Split string into array
- `Join(strings, joinBy)` - Join array into string
- `Replace(source, searchFor, replaceWith)` - Replace string occurrences
- `ReplaceChars(string, searchForChars, replaceWith)` - Replace characters
- `Trim(source)` - Trim whitespace
- `Escape(source)` - Escape special characters
- `EscapeHost(source...)` - Escape for host OS
- `EscapeWindows(source...)` - Escape for Windows
- `EscapeBash(source...)` - Escape for Bash
- `EscapeMSBuild(string)` - Escape for MSBuild

#### List Operations
- `ForEach(array, function, properties?)` - Apply function to each element
- `ContainsListElement(array, element)` - Check if array contains element
- `Length(array)` - Get length of array or string
- `IsEmpty(array)` - Check if array or string is empty
- `Unique(array)` - Remove duplicate elements
- `RemoveDuplicates(array, value)` - Remove duplicates of specific value
- `Sort(array)` - Sort array elements
- `Concat(arrays...)` - Concatenate multiple arrays

#### File System Operations
- `GeneratedFiles(wildcard)` - Get list of generated files matching wildcard
- `SourceFiles(wildcard)` - Get list of source files matching wildcard
- `ReadFile(filename, byDigest?)` - Read file contents
- `FileExists(filename)` - Check if file exists
- `LinkExists(filename)` - Check if symbolic link exists
- `ResolveSymbolicLink(filename)` - Resolve symbolic link
- `DirectoryExists(filename)` - Check if directory exists
- `FileOrDirectoryExists(filename)` - Check if file or directory exists
- `FindFilesIn(path, wildcard, excludeWildcards?)` - Find files in directory
- `FindDirectoriesIn(path, wildcard, excludeWildcards?)` - Find directories
- `FindFilesRecursiveIn(path, wildcard, excludeWildcards?)` - Find files recursively
- `FindDirectoriesRecursiveIn(path, wildcard, excludeWildcards?)` - Find directories recursively

`ReadFile`, the existence checks, `ResolveSymbolicLink` and the directory searches resolve relative paths from the
directory of the file containing the expression.

`ExecuteCommand` runs in MTool's working directory and requires absolute paths for its state file and inputs.

## Generator System

### Supported Generators
- **Xcode** - macOS/iOS development
- **Visual Studio** - Windows development

### Generator Settings
Generators can be configured through `.MSettings` files:
```malterlib-build
GeneratorSetting
{
	XcodeVersion "14.0"
	VisualStudioVersion "2022"
	CMakeMinimumVersion "3.20"
}
```

### Build Scripts
The pre-build, pre-link, post-build and custom scripts of a target get what they use from the DSL, as
`@(Target.IntermediateDirectory)`, which is the same with every generator. The variables that an IDE sets for its scripts
aren't part of that: Ninja and Visual Studio set none of Xcode's. Xcode runs the pre-build and custom scripts of a target
that it splits into a target per C type in an aggregate target with the settings of the target, so they see the settings
that the generator writes, as `PRODUCT_NAME` and `TARGET_TEMP_DIR`, but not those that Xcode derives from the type of the
product, as `EXECUTABLE_PATH` and `FULL_PRODUCT_NAME`, and `TARGET_NAME` is that of the aggregate target.

## Repository Management

The BuildSystem includes integrated repository management:

### Repository Configuration
```malterlib-build
%Repository "Malterlib"
{
	Repository
	{
		Path "."
		Type "git"
		Remote "origin"
		DefaultBranch "master"
	}
}
```

### Repository Operations
- Status checking
- Branch management
- Synchronized operations across multiple repos
- Git LFS support for binary dependencies
- Repository commands run at most twice the virtual cores, and at least 32, git processes at once. `Malterlib_GitConcurrency`
  in the environment sets another limit, for example a lower one where the network can't take that many clones at once.
- The repository commands that select repositories, such as `status`, `push`, `git`, `branch -f`, `list-commits`, `format`, `validate` and `tidy`,
  take `-n` (`--repo-name`): a wildcard matched against each repository's path relative to the root, `.` for the root
  itself, or several separated by commas, of which a repository has to match one, as in `./mib push -n 'SharedPackages/*,.' -p`.
  There a backslash escapes the next character, as `\,` for a comma of a wildcard. A JSON array of wildcards works too, as
  JSON strings, where a comma needs no escape. A repeated `-n` replaces the earlier one. The default is `*`, and an empty
  `-n`, such as `''` or `'[]'`, matches no repository.
- `./mib list-repos [--json]` lists the repositories the checkout defines, the root included, with the `.MRepo` file, the key
  as it is written there and the commit that pin each; it updates nothing. `Binary` is whether a repository keeps its files
  in the LFS release store, whose files a review can't read, not whether it holds binaries.
- After `update-repos`, the LFS files of the repositories it changed become reflinks of the LFS storage (`git lfs dedup`), on
  filesystems that support them; `MalterlibRepositoryLfsDedup false` turns it off. Dedup clones every LFS file again, which
  makes git rehash them, so repositories the update didn't change are left alone.
- `./mib push` plans every push, from the heads that `ls-remote` reports where each push goes, the remote's push URLs, which
  have to agree, and checks the whole plan before it pushes anything. A forced push of a default branch leases on, and tags, the head it overwrites, which has to be the commit
  the parent's default branch on origin pins; other branches lease on the head last fetched. `--pretend --json` prints the
  plan.

### Removed Repositories
Almost every command updates the repositories of the checkout, unless it is given `--skip-update`, and the commands of all
build systems of the checkout wait for each other while they do (`BuildSystem/.mib_repositories_lock`).

- Each build system decides from its own settings which repositories it uses, and records them in `RepositoryState.json`
  in its output directory. `BuildSystem/BuildSystems.json` lists the build systems of the checkout with what each uses.
- A repository is removed when no build system uses it any more. The command of the last build system that used it lists
  it and stops, until `./mib update-repos --output-directory <Dir> '--reconcile-removed=<Wildcard>:<leave|delete>'`
  reconciles it. The repositories of a build system whose state is gone are reported by the next command.
- `Repository.ReconcileRemoved "Leave"` leaves a removed repository on disk without stopping. It is set on the repositories
  of binaries, which other build systems use for other platforms. It needs an MTool of `MToolVersion` 6 or later, so the
  binaries set it under `MalterlibRepositoryReconcileRemoved`.
- Repositories that are left on disk are kept in `BuildSystems.json`. `--ignore-leave` reconciles them, and the removed
  repositories, as if none set `Repository.ReconcileRemoved "Leave"`, so that `--reconcile-removed` can delete them.

### Manual Checkouts
mib records the expected branch in `MalterlibBranch` in each sub-repository's Git directory, separately for each worktree.
It writes the record when an update finds or checks out the expected branch and during `branch -f` and `unbranch -f`.

When a sub-repository needs to switch, mib accepts a named branch if it matches the record, corresponds to a local
branch of the root, or the sub-repository has no record. This lets checkouts made by older MTool versions follow the root.

For other checkouts, including detached HEAD, use `--reconcile-checkout=<Wildcard>:switch` to allow the switch.
If the switch needs reconciliation, compare the tip of the branch being checked out with the commit pinned for the
repository. Follow [Reconciling Sub-Repositories](../Core/CLAUDE.md#reconciling-sub-repositories) to choose an action.
Pass any `--reconcile` action you choose in the same command. `(Resolve manually)` is a recommendation to reconcile by hand.

mib stashes local changes by default, using the branch name or `detached-<Commit>` as a label. Use `--no-stash` to skip
stashing before the switch. Before switching from detached HEAD with `--reconcile-checkout`, mib lists commits that no
local branch, remote-tracking branch or tag contains.

A Git root must be on a named branch for a normal update. Use `--skip-update` to run a command with a detached Git root.
For a root without Git metadata, mib reads `.malterlib-branch` and uses `master` when the file is absent or empty.

`MalterlibRepositoryHardReset=true` bypasses the checkout checks and records the resulting branches.

### Verify Hook
`./mib update-repos --verify-hook <Command>` lets a caller verify every change before it reaches a working tree, such as a
review bot that only lets reviewed content onto disk. `update-repos` works breadth first, a level of repositories at a time:
it fetches the level and clones its new repositories without a checkout, runs the command with the level's changes as a
JSON batch on stdin, and only checks them out when the command exits with 0. The submodules of a level are a batch of their
own, of the active submodules at the commits in their parent's index, which are the commits checked out. Checkouts that
can't be verified, such as a repository without a pin or with a pin that isn't a full commit hash, a rebase, recovering a
missing origin or a deinitialized submodule that kept its repository, fail instead. The option only exists on the command
line, so evaluated build files can't change it.

### Base Branches
A branch stacked on another branch that hasn't landed yet has that branch as its base. `./mib base <Branch>` sets the base of
the root's current branch, `./mib base` shows it and `./mib base --clear` removes it; `./mib branch <Name> --base-branch
<Branch>` creates a branch with its base. Each branch has a base of its own, in `.malterlib-base` in the root, a JSON object
from branch to base that git doesn't track.

- `repo-commit`, `status` and `list-commits` compare with `origin/<Base>` instead of the default branch, in each repository
  that has the base branch on origin, so they only see the commits above the base. `--base-branch` overrides the base for
  one run.
- Repositories without the base branch on origin, such as those the base doesn't change or all of them once the base has
  landed and its branches are deleted, compare with their default branch.
- A base that names the root's default branch, as `--base-branch master` does, is each repository's own default branch,
  whatever its name there, the same as no base.
- Whether a branch needs a push never uses the base. `push` and `status` only treat a branch as pushed when its commits are
  on the branch itself or the default branch: a base branch can be force-pushed, which would orphan commits that only it
  holds.

### Signing and Verification

Before changing a signing policy, updating trusted roots or releasing a bootstrap package, read the relevant guide.

- [Check binary repositories and understand Git hook verification](Documentation/RepositorySignatures.md)
- [Manage trusted roots](Documentation/TrustedRoots.md)
- [Prepare, release and install bootstrap packages](Documentation/BootstrapPackage.md)

### Generator State
A generation deletes the files that the previous generation of its build system generated and it doesn't, from the
generator states in `GeneratorStates` of the output directory, so an MTool of another version has to read them.

- A state starts with its version and the oldest version that can read it, then the generated files and the other state.
  A later version only adds state after what earlier versions stream, so they read what they know and skip the rest.
- A format that earlier versions can't read raises the oldest reader, so they reject it; a state that can't be read is
  reported, since the files that only it lists stay on disk.
- Version 0x122, which streamed the generated files after other state, is still read.

## Testing

### Test Structure
Tests are organized in `Test/` directory:
- `Test_Malterlib_BuildSystem_General.cpp` - General functionality tests
- `Test_Malterlib_BuildSystem_Generate.cpp` - Generation tests
- `Test_Malterlib_BuildSystem_Parse.cpp` - Parser tests
- `Test_Malterlib_BuildSystem_Syntax.cpp` - Syntax tests

### Test Files
`TestFiles/` contains various test configurations demonstrating DSL features:
- Basic configurations (Simple, Empty)
- Advanced features (ForEach, Conditions, Functions)
- Type system (Types, DefaultedTypes, DynamicValue)
- Generation (GenerateFile, Expand)

## Integration with mib Tool

The BuildSystem module is the engine behind the `mib` command-line tool. Key integration points:

## Performance Considerations

### Parallel Processing
The BuildSystem uses parallel processing for:
- File parsing
- Dependency resolution
- Project generation
- Repository operations

### String Caching
The module uses `CStringCache` for efficient string handling:
```cpp
CStringCache StringCache;
CPropertyKey Key(StringCache, "PropertyName");
```

## Code Standards Specific to BuildSystem

### Naming Conventions for DSL Elements
- **Targets**: `Lib_`, `Exe_`, `Com_`, `Tool_` prefixes
- **Workspaces**: Descriptive names matching module or purpose
- **Properties**: CamelCase without prefixes in DSL
- **Functions**: CamelCase for DSL built-ins

### File Organization
- Keep `.MHeader` files at module root
- Place `.MTarget` files near their implementation
- Group related configurations in subdirectories

### DSL Best Practices
- Use conditions sparingly for clarity
- Prefer composition over complex conditions
- Document non-obvious property dependencies
- Use type annotations for custom types

### Example Following Standards
```malterlib-build
// Proper indentation and spacing in DSL files
%Target "Lib_Malterlib_BuildSystem"
{
	Target
	{
		Name "Lib_Malterlib_BuildSystem"
		Type "StaticLibrary"
	}

	// Group related properties
	Property
	{
		OutputDirectory: string = "/opt/Deploy/BuildSystem"
		IntermediateDirectory: string = "/opt/Build/BuildSystem"
	}

	// Use clear condition grouping
	Compile
	{
		PreprocessorDefines =+ ["DEBUG", "ASSERTIONS"]
		{
			!!Configuration "Debug"
		}

		PreprocessorDefines =+ ["NDEBUG", "OPTIMIZE"]
		{
			!!Configuration "Release"
		}
	}

	// Organize files logically
	%Group "Public"
	{
		%File "Include/^*"
	}

	%Group "Implementation"
	{
		%File "Source/^*"
	}

	// Clear dependency declarations
	%Dependency "Lib_Malterlib_Core"
}
```

## Debugging Build Configurations

### Trace Property Resolution
```malterlib-build
Property
{
	TestProperty "Value"
	{
		#Debug "TraceEval,TraceCondition"
	}
}
```

## Common Patterns

### Conditional Compilation
```malterlib-build
%File "platform_specific.cpp"
{
	!!PlatformFamily "Windows"
}

%File "platform_specific.mm"
{
	!!PlatformFamily "macOS"
}
```

## Important Notes

- The BuildSystem is the foundation of Malterlib's build infrastructure
- Changes to this module can affect the entire build process
- Always test generator changes on all supported platforms
- The DSL parser is recursive descent with backtracking
- String interpolation uses `` ` `` backticks with `@()` for expressions
- Property evaluation is lazy and cached for performance
- The module supports distributed builds through NConcurrency
- File patterns use `^` for recursive matching
- Conditions are evaluated at generation time, not build time
- The build system maintains a dependency graph for incremental builds
