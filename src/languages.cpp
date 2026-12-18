// NightCode - language registry implementation.
//
// The style-id switches below are keyed on SciLexer.h names. Style ids are only
// unique *within* a lexer, which is why the role mapping is part of the language
// row instead of one shared switch. Comments cite the VS Code scope the role
// stands in for when the mapping is not obvious.
#include "languages.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cwctype>
#include <deque>
#include <iterator>
#include <string>

#include "SciLexer.h"
#include "i18n.hpp"
#include "syntax.hpp"

namespace nc {
namespace {

// ---------------------------------------------------------------- extensions

const char *const kExtC[] = {"c"};
const char *const kExtCpp[] = {"cpp", "cc", "cxx", "c++", "hpp", "hh", "hxx",
                               "h++", "h",   "inl", "ipp", "tpp"};
const char *const kExtCSharp[] = {"cs", "csx"};
const char *const kExtJava[] = {"java"};
const char *const kExtJavaScript[] = {"js", "mjs", "cjs", "jsx"};
const char *const kExtTypeScript[] = {"ts", "mts", "cts", "tsx"};
const char *const kExtGo[] = {"go"};
const char *const kExtPython[] = {"py", "pyw", "pyi"};
const char *const kExtJson[] = {"json", "jsonc", "jsonl", "webmanifest"};
const char *const kExtMarkdown[] = {"md", "markdown", "mdown", "mkd", "mdx"};
const char *const kExtHtml[] = {"html", "htm", "xhtml", "shtml"};
const char *const kExtXml[] = {"xml", "xsl", "xslt", "xsd", "svg", "plist", "csproj", "vcxproj", "props", "targets"};
const char *const kExtCss[] = {"css"};
const char *const kExtYaml[] = {"yml", "yaml"};
const char *const kExtShell[] = {"sh", "bash", "ksh", "zsh"};
const char *const kExtPowerShell[] = {"ps1", "psm1", "psd1"};
const char *const kExtBatch[] = {"bat", "cmd"};
const char *const kExtSql[] = {"sql"};
const char *const kExtRust[] = {"rs"};
const char *const kExtToml[] = {"toml"};
const char *const kExtIni[] = {"ini", "cfg", "conf", "properties", "editorconfig"};
const char *const kExtDiff[] = {"diff", "patch"};
const char *const kExtMakefile[] = {"mk", "mak"};
const char *const kExtCMake[] = {"cmake"};
const char *const kExtLua[] = {"lua"};
const char *const kExtRuby[] = {"rb", "rake", "gemspec", "ru"};
const char *const kExtPerl[] = {"pl", "pm", "pod", "t"};
const char *const kExtPhp[] = {"php", "phtml", "php3", "php4", "php5"};
const char *const kExtLatex[] = {"tex", "sty", "cls", "bib", "ltx"};
const char *const kExtDart[] = {"dart"};

const char *const kNameMakefile[] = {"makefile", "gnumakefile", "bsdmakefile"};
const char *const kNameCMake[] = {"cmakelists.txt"};
const char *const kNameRuby[] = {"rakefile", "gemfile", "guardfile", "vagrantfile", "podfile"};

// ---------------------------------------------------------------- keywords

const char *const kCKeywords =
    "auto break case char const continue default do double else enum extern float for goto if "
    "inline int long register restrict return short signed sizeof static struct switch typedef "
    "union unsigned void volatile while _Alignas _Alignof _Atomic _Bool _Complex _Generic "
    "_Imaginary _Noreturn _Static_assert _Thread_local";
const char *const kCTypes =
    "int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t size_t ptrdiff_t "
    "FILE HANDLE HWND DWORD UINT BOOL RECT POINT";

const char *const kCppKeywords =
    "alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t "
    "char16_t char32_t class compl concept const consteval constexpr constinit const_cast "
    "continue co_await co_return co_yield decltype default delete do double dynamic_cast "
    "else enum explicit export extern false float for friend goto if inline int long mutable "
    "namespace new noexcept not not_eq nullptr operator or or_eq private protected public "
    "register reinterpret_cast requires return short signed sizeof static static_assert "
    "static_cast struct switch template this thread_local throw true try typedef typeid "
    "typename union unsigned using virtual void volatile wchar_t while xor xor_eq "
    "override final import module";
const char *const kCppTypes =
    "std string vector map set unordered_map unordered_set shared_ptr unique_ptr weak_ptr "
    "optional variant tuple array deque list forward_list size_t int8_t int16_t int32_t "
    "int64_t uint8_t uint16_t uint32_t uint64_t intptr_t uintptr_t FILE HANDLE HWND HINSTANCE "
    "LPCWSTR LPSTR DWORD UINT BOOL RECT POINT";

const char *const kCSharpKeywords =
    "abstract as base bool break byte case catch char checked class const continue decimal "
    "default delegate do double else enum event explicit extern false finally fixed float for "
    "foreach goto if implicit in int interface internal is lock long namespace new null object "
    "operator out override params private protected public readonly ref return sbyte sealed "
    "short sizeof stackalloc static string struct switch this throw true try typeof uint ulong "
    "unchecked unsafe ushort using virtual void volatile while async await dynamic get set value "
    "var yield record init global partial where when nameof";
const char *const kCSharpTypes =
    "bool byte char decimal double float int long object sbyte short string uint ulong ushort "
    "void List Dictionary IEnumerable Task Exception Console Math String";

const char *const kJavaKeywords =
    "abstract assert boolean break byte case catch char class const continue default do double "
    "else enum extends final finally float for goto if implements import instanceof int "
    "interface long native new package private protected public return short static strictfp "
    "super switch synchronized this throw throws transient try void volatile while true false "
    "null var record sealed permits yield";
const char *const kJavaTypes =
    "String Object Integer Boolean Double Long Float Short Byte Character List Map Set "
    "ArrayList HashMap HashSet Optional Stream Exception System Math";

const char *const kJavaScriptKeywords =
    "async await break case catch class const continue debugger default delete do else export "
    "extends false finally for from function get if import in instanceof let new null of return "
    "set static super switch this throw true try typeof var void while with yield";
const char *const kJavaScriptTypes =
    "Array Boolean Date Error JSON Map Math Number Object Promise Proxy RegExp Set String Symbol "
    "WeakMap WeakSet console document window undefined NaN Infinity";

const char *const kTypeScriptKeywords =
    "abstract any as asserts async await break case catch class const constructor continue "
    "debugger declare default delete do else enum export extends false finally for from function "
    "get global if implements import in infer instanceof interface is keyof let module namespace "
    "new null number object of override private protected public readonly require return "
    "satisfies set static string super switch symbol this throw true try type typeof unique "
    "unknown var void while yield";
const char *const kTypeScriptTypes =
    "Array Boolean Date Error JSON Map Math Number Object Promise Proxy RegExp Set String Symbol "
    "WeakMap WeakSet console document window undefined NaN Infinity Partial Required Readonly "
    "Record Pick Omit Exclude Extract NonNullable ReturnType Parameters Awaited";

const char *const kGoKeywords =
    "break case chan const continue default defer else fallthrough for func go goto if import "
    "interface map package range return select struct switch type var true false nil iota";
const char *const kGoTypes =
    "bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune "
    "string uint uint8 uint16 uint32 uint64 uintptr any comparable make new len cap append copy "
    "delete panic recover";

const char *const kPythonKeywords =
    "False None True and as assert async await break class continue def del elif else except "
    "finally for from global if import in is lambda nonlocal not or pass raise return try while "
    "with yield match case";
const char *const kPythonBuiltins =
    "abs all any ascii bin bool breakpoint bytearray bytes callable chr classmethod compile "
    "complex delattr dict dir divmod enumerate eval exec filter float format frozenset getattr "
    "globals hasattr hash help hex id input int isinstance issubclass iter len list locals map "
    "max memoryview min next object oct open ord pow print property range repr reversed round "
    "set setattr slice sorted staticmethod str sum super tuple type vars zip __import__ "
    "Exception ValueError TypeError KeyError IndexError RuntimeError StopIteration";

const char *const kSqlKeywords =
    "add all alter and any as asc backup begin between by case check column commit constraint "
    "create cursor database declare default delete desc distinct drop else end exec exists "
    "fetch foreign from full function group having if in index inner insert into is join key "
    "left like limit loop not null offset on or order outer primary procedure references "
    "return returning right rollback select set table then top transaction trigger union unique "
    "update values view where while with";
const char *const kSqlTypes =
    "bigint binary bit boolean char date datetime decimal float int integer money nchar numeric "
    "nvarchar real smallint text time timestamp tinyint varbinary varchar";

const char *const kShellKeywords =
    "alias bg break builtin case cd command continue do done echo elif else esac eval exec exit "
    "export false fg fi for function getopts hash if in jobs kill let local popd printf pwd read "
    "readonly return select set shift source test then time times trap true type typeset ulimit "
    "umask unalias unset until wait while";

const char *const kPowerShellKeywords =
    "begin break catch class continue data define do dynamicparam else elseif end enum exit "
    "filter finally for foreach from function if in param process return switch throw trap try "
    "until using var while";
const char *const kPowerShellCmdlets =
    "Add-Content Add-Member Clear-Content Copy-Item ForEach-Object Get-ChildItem Get-Command "
    "Get-Content Get-Help Get-Item Get-Location Get-Member Get-Process Get-Service Invoke-Command "
    "Move-Item New-Item Out-File Remove-Item Rename-Item Select-Object Set-Content Set-Item "
    "Set-Location Sort-Object Start-Process Stop-Process Test-Path Where-Object Write-Host "
    "Write-Output";
const char *const kPowerShellAliases =
    "cat cd cp dir echo gc gci gi gm gps gs iex ls mv pwd rm sc select sl where";
const char *const kPowerShellDoc =
    "synopsis description parameter example returns notes link";

const char *const kBatchInternal =
    "assoc call cd chdir cls copy date del dir echo endlocal erase exit for ftype goto if md "
    "mkdir move path pause popd prompt pushd rd rem ren rename rmdir set setlocal shift start "
    "time title type ver verify vol";
const char *const kBatchExternal =
    "attrib chkdsk choice cmd comp convert defrag diskcomp diskcopy doskey fc find findstr "
    "format graftabl help ipconfig label mode more net pathping ping powercfg reg robocopy route "
    "runas sc schtasks shutdown sort subst systeminfo taskkill tasklist tree xcopy";

const char *const kYamlKeywords = "true false null yes no on off True False Null Yes No On Off";
const char *const kTomlKeywords = "true false";
const char *const kJsonKeywords = "true false null";

const char *const kRustKeywords =
    "as async await break const continue crate dyn else enum extern false fn for if impl in let "
    "loop match mod move mut pub ref return self Self static struct super trait true type unsafe "
    "use where while";
const char *const kRustTypes =
    "bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize String Vec "
    "Option Result Box Rc Arc HashMap HashSet";

const char *const kCMakeCommands =
    "add_compile_definitions add_compile_options add_custom_command add_custom_target "
    "add_definitions add_dependencies add_executable add_library add_link_options "
    "add_subdirectory add_test cmake_host_system_information cmake_minimum_required "
    "cmake_parse_arguments cmake_path cmake_policy configure_file define_property "
    "enable_language enable_testing execute_process export file find_file find_library "
    "find_package find_path find_program foreach function get_cmake_property "
    "get_directory_property get_filename_component get_property if include include_directories "
    "include_external_msproject include_guard install link_directories list macro "
    "mark_as_advanced math message option project remove_definitions return separate_arguments "
    "set set_directory_properties set_property source_group string target_compile_definitions "
    "target_compile_features target_compile_options target_include_directories "
    "target_link_directories target_link_libraries target_link_options target_precompile_headers "
    "target_sources try_compile try_run unset variable_watch while";
const char *const kCMakeParameters =
    "AND OR NOT COMMAND DEFINED EXISTS IS_ABSOLUTE IS_DIRECTORY IS_READABLE IS_SYMLINK "
    "IS_WRITABLE MATCHES STREQUAL VERSION_EQUAL VERSION_GREATER VERSION_LESS";

const char *const kMakeDirectives =
    "include -include sinclude define endef ifdef ifndef ifeq ifneq else endif export unexport "
    "override private vpath undefine";

const char *const kLuaKeywords =
    "and break do else elseif end false for function goto if in local nil not or repeat return "
    "then true until while";
const char *const kLuaBasic =
    "assert collectgarbage dofile error getmetatable ipairs load loadfile next pairs pcall print "
    "rawequal rawget rawlen rawset require select setmetatable tonumber tostring type xpcall";
const char *const kLuaLibraries =
    "abs acos asin atan ceil cos deg exp floor fmod log max min modf pi rad random randomseed sin "
    "sqrt tan tointeger type ult byte char dump find format gmatch gsub len lower match pack rep "
    "reverse sub unpack upper close flush input lines open output popen read seek setvbuf write "
    "concat insert move remove sort";

const char *const kRubyKeywords =
    "BEGIN END alias and begin break case class def defined? do else elsif end ensure for if in "
    "module next nil not or redo rescue retry return self super then true false undef unless "
    "until when while yield require require_relative include extend attr_accessor attr_reader "
    "attr_writer private protected public";

const char *const kPerlKeywords =
    "my our local sub use package require if elsif else unless while until for foreach do last "
    "next redo return die warn print say defined undef and or not eq ne lt gt le ge cmp x qw q "
    "qq qx m s tr y";

const char *const kPhpKeywords =
    "abstract and array as break callable case catch class clone const continue declare default "
    "die do echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile eval exit "
    "extends final finally fn for foreach function global goto if implements include include_once "
    "instanceof insteadof interface isset list match namespace new or print private protected "
    "public readonly require require_once return static switch throw trait try unset use var while "
    "xor yield true false null";

const char *const kDartPrimary =
    "assert break case catch class const continue default do else enum extends false final "
    "finally for if in is new null rethrow return super switch this throw true try var void while "
    "with";
const char *const kDartSecondary =
    "abstract as async await covariant deferred dynamic export extension external factory "
    "Function get hide implements import interface late library mixin on operator part required "
    "set show static sync typedef yield";
const char *const kDartTypes =
    "bool double int num String Object List Map Set Future Stream Iterable Never void dynamic";

// ---------------------------------------------------------------- style roles
//
// Each switch mirrors the LexicalClass table in the matching Lexilla lexer, so a
// new style shows up as Default (editor foreground) instead of silently taking
// the colour of an unrelated role.

TokenRole roleForCpp(int style) { return roleForCppStyle(style); }

TokenRole roleForPlain(int) { return TokenRole::Default; }

TokenRole roleForPython(int style) {
    switch (style) {
        case SCE_P_COMMENTLINE:
        case SCE_P_COMMENTBLOCK:
            return TokenRole::Comment;
        case SCE_P_NUMBER:
            return TokenRole::Number;
        case SCE_P_STRING:
        case SCE_P_CHARACTER:
        case SCE_P_TRIPLE:
        case SCE_P_TRIPLEDOUBLE:
        case SCE_P_STRINGEOL:
        case SCE_P_FSTRING:
        case SCE_P_FCHARACTER:
        case SCE_P_FTRIPLE:
        case SCE_P_FTRIPLEDOUBLE:
            return TokenRole::String;
        case SCE_P_WORD:
            return TokenRole::Keyword;
        case SCE_P_CLASSNAME:
            return TokenRole::Class;
        case SCE_P_DEFNAME:
            return TokenRole::Function;
        case SCE_P_OPERATOR:
            return TokenRole::Operator;
        case SCE_P_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_P_WORD2:
            // LexPython: "Highlighted identifiers" (builtins): VS Code colors
            // print/len/super as support.function.
            return TokenRole::Function;
        case SCE_P_DECORATOR:
            return TokenRole::Function;
        case SCE_P_ATTRIBUTE:
            return TokenRole::Identifier;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForJson(int style) {
    switch (style) {
        case SCE_JSON_NUMBER:
            return TokenRole::Number;
        case SCE_JSON_STRING:
        case SCE_JSON_STRINGEOL:
        case SCE_JSON_URI:
        case SCE_JSON_COMPACTIRI:
            return TokenRole::String;
        case SCE_JSON_PROPERTYNAME:
            return TokenRole::Identifier;
        case SCE_JSON_ESCAPESEQUENCE:
            return TokenRole::Escape;
        case SCE_JSON_LINECOMMENT:
        case SCE_JSON_BLOCKCOMMENT:
            return TokenRole::Comment;
        case SCE_JSON_OPERATOR:
            return TokenRole::Operator;
        case SCE_JSON_KEYWORD:
        case SCE_JSON_LDKEYWORD:
            return TokenRole::Keyword;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForMarkdown(int style) {
    switch (style) {
        case SCE_MARKDOWN_HEADER1:
        case SCE_MARKDOWN_HEADER2:
        case SCE_MARKDOWN_HEADER3:
        case SCE_MARKDOWN_HEADER4:
        case SCE_MARKDOWN_HEADER5:
        case SCE_MARKDOWN_HEADER6:
            // markdown.css: headings are #569CD6, the same blue as keywords.
            return TokenRole::Keyword;
        case SCE_MARKDOWN_BLOCKQUOTE:
            return TokenRole::Comment;
        case SCE_MARKDOWN_LINK:
            // markup.underline.link: closest existing role is the link blue.
            return TokenRole::Constant;
        case SCE_MARKDOWN_CODE:
        case SCE_MARKDOWN_CODE2:
        case SCE_MARKDOWN_CODEBK:
            return TokenRole::String;
        case SCE_MARKDOWN_HRULE:
        case SCE_MARKDOWN_ULIST_ITEM:
        case SCE_MARKDOWN_OLIST_ITEM:
            return TokenRole::Operator;
        case SCE_MARKDOWN_FRONT_MARK:
            return TokenRole::Comment;
        case SCE_MARKDOWN_FRONT_KEY:
            return TokenRole::Identifier;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForHtml(int style) {
    if (style >= SCE_HJ_START && style <= SCE_HJ_TEMPLATELITERAL) {
        switch (style) {
            case SCE_HJ_COMMENT:
            case SCE_HJ_COMMENTLINE:
                return TokenRole::Comment;
            case SCE_HJ_COMMENTDOC:
                return TokenRole::DocComment;
            case SCE_HJ_NUMBER:
                return TokenRole::Number;
            case SCE_HJ_WORD:
                return TokenRole::Identifier;
            case SCE_HJ_KEYWORD:
                return TokenRole::Keyword;
            case SCE_HJ_DOUBLESTRING:
            case SCE_HJ_SINGLESTRING:
            case SCE_HJ_STRINGEOL:
            case SCE_HJ_REGEX:
            case SCE_HJ_TEMPLATELITERAL:
                return TokenRole::String;
            case SCE_HJ_SYMBOLS:
                return TokenRole::Operator;
            default:
                return TokenRole::Default;
        }
    }
    if (style >= SCE_HPHP_DEFAULT && style <= SCE_HPHP_OPERATOR) {
        switch (style) {
            case SCE_HPHP_COMMENT:
            case SCE_HPHP_COMMENTLINE:
                return TokenRole::Comment;
            case SCE_HPHP_NUMBER:
                return TokenRole::Number;
            case SCE_HPHP_WORD:
                return TokenRole::Keyword;
            case SCE_HPHP_VARIABLE:
            case SCE_HPHP_HSTRING_VARIABLE:
            case SCE_HPHP_COMPLEX_VARIABLE:
                return TokenRole::Variable;
            case SCE_HPHP_HSTRING:
            case SCE_HPHP_SIMPLESTRING:
                return TokenRole::String;
            case SCE_HPHP_OPERATOR:
                return TokenRole::Operator;
            default:
                return TokenRole::Default;
        }
    }
    switch (style) {
        case SCE_H_COMMENT:
        case SCE_H_XCCOMMENT:
        case SCE_H_SGML_COMMENT:
        case SCE_H_SGML_1ST_PARAM_COMMENT:
            return TokenRole::Comment;
        case SCE_H_TAG:
        case SCE_H_TAGUNKNOWN:
        case SCE_H_TAGEND:
            return TokenRole::Keyword;
        case SCE_H_ATTRIBUTE:
        case SCE_H_ATTRIBUTEUNKNOWN:
            return TokenRole::Identifier;
        case SCE_H_NUMBER:
            return TokenRole::Number;
        case SCE_H_DOUBLESTRING:
        case SCE_H_SINGLESTRING:
        case SCE_H_VALUE:
        case SCE_H_SGML_DOUBLESTRING:
        case SCE_H_SGML_SIMPLESTRING:
        case SCE_H_CDATA:
            return TokenRole::String;
        case SCE_H_ENTITY:
        case SCE_H_SGML_ENTITY:
            return TokenRole::Constant;
        case SCE_H_OTHER:
        case SCE_H_XMLSTART:
        case SCE_H_XMLEND:
        case SCE_H_QUESTION:
        case SCE_H_SGML_SPECIAL:
            return TokenRole::Operator;
        case SCE_H_ASP:
        case SCE_H_ASPAT:
        case SCE_H_SGML_COMMAND:
        case SCE_H_SGML_1ST_PARAM:
        case SCE_H_SGML_ERROR:
            return TokenRole::Preprocessor;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForCss(int style) {
    switch (style) {
        case SCE_CSS_COMMENT:
            return TokenRole::Comment;
        case SCE_CSS_TAG:
        case SCE_CSS_CLASS:
        case SCE_CSS_ID:
        case SCE_CSS_PSEUDOCLASS:
        case SCE_CSS_PSEUDOELEMENT:
        case SCE_CSS_EXTENDED_PSEUDOCLASS:
        case SCE_CSS_EXTENDED_PSEUDOELEMENT:
        case SCE_CSS_GROUP_RULE:
            return TokenRole::Keyword;
        case SCE_CSS_OPERATOR:
            return TokenRole::Operator;
        case SCE_CSS_IDENTIFIER:
        case SCE_CSS_IDENTIFIER2:
        case SCE_CSS_IDENTIFIER3:
        case SCE_CSS_ATTRIBUTE:
        case SCE_CSS_UNKNOWN_IDENTIFIER:
        case SCE_CSS_UNKNOWN_PSEUDOCLASS:
            return TokenRole::Identifier;
        case SCE_CSS_VALUE:
        case SCE_CSS_EXTENDED_IDENTIFIER:
            // CSS values (auto, none, 1px, #fff) read as support.constant.
            return TokenRole::Constant;
        case SCE_CSS_VARIABLE:
            return TokenRole::Variable;
        case SCE_CSS_IMPORTANT:
        case SCE_CSS_DIRECTIVE:
            return TokenRole::Preprocessor;
        case SCE_CSS_DOUBLESTRING:
        case SCE_CSS_SINGLESTRING:
            return TokenRole::String;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForYaml(int style) {
    switch (style) {
        case SCE_YAML_COMMENT:
            return TokenRole::Comment;
        case SCE_YAML_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_YAML_KEYWORD:
            return TokenRole::Keyword;
        case SCE_YAML_NUMBER:
            return TokenRole::Number;
        case SCE_YAML_REFERENCE:
            return TokenRole::Constant;
        case SCE_YAML_DOCUMENT:
            return TokenRole::Preprocessor;
        case SCE_YAML_TEXT:
            return TokenRole::String;
        case SCE_YAML_OPERATOR:
            return TokenRole::Operator;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForShell(int style) {
    switch (style) {
        case SCE_SH_COMMENTLINE:
            return TokenRole::Comment;
        case SCE_SH_NUMBER:
            return TokenRole::Number;
        case SCE_SH_WORD:
            return TokenRole::Keyword;
        case SCE_SH_STRING:
        case SCE_SH_CHARACTER:
        case SCE_SH_BACKTICKS:
        case SCE_SH_HERE_Q:
            return TokenRole::String;
        case SCE_SH_OPERATOR:
            return TokenRole::Operator;
        case SCE_SH_IDENTIFIER:
        case SCE_SH_SCALAR:
            return TokenRole::Identifier;
        case SCE_SH_PARAM:
            return TokenRole::Variable;
        case SCE_SH_HERE_DELIM:
            return TokenRole::Preprocessor;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForPowerShell(int style) {
    switch (style) {
        case SCE_POWERSHELL_COMMENT:
        case SCE_POWERSHELL_COMMENTSTREAM:
            return TokenRole::Comment;
        case SCE_POWERSHELL_COMMENTDOCKEYWORD:
            return TokenRole::DocComment;
        case SCE_POWERSHELL_STRING:
        case SCE_POWERSHELL_CHARACTER:
        case SCE_POWERSHELL_HERE_STRING:
        case SCE_POWERSHELL_HERE_CHARACTER:
            return TokenRole::String;
        case SCE_POWERSHELL_NUMBER:
            return TokenRole::Number;
        case SCE_POWERSHELL_VARIABLE:
            return TokenRole::Variable;
        case SCE_POWERSHELL_OPERATOR:
            return TokenRole::Operator;
        case SCE_POWERSHELL_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_POWERSHELL_KEYWORD:
            return TokenRole::Keyword;
        case SCE_POWERSHELL_CMDLET:
        case SCE_POWERSHELL_ALIAS:
        case SCE_POWERSHELL_FUNCTION:
            return TokenRole::Function;
        case SCE_POWERSHELL_USER1:
            return TokenRole::Identifier;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForBatch(int style) {
    switch (style) {
        case SCE_BAT_COMMENT:
            return TokenRole::Comment;
        case SCE_BAT_WORD:
            return TokenRole::Keyword;
        case SCE_BAT_LABEL:
            return TokenRole::Function;
        case SCE_BAT_HIDE:
            return TokenRole::Preprocessor;
        case SCE_BAT_COMMAND:
            return TokenRole::Function;
        case SCE_BAT_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_BAT_OPERATOR:
            return TokenRole::Operator;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForSql(int style) {
    switch (style) {
        case SCE_SQL_COMMENT:
        case SCE_SQL_COMMENTLINE:
        case SCE_SQL_SQLPLUS_COMMENT:
            return TokenRole::Comment;
        case SCE_SQL_COMMENTDOC:
        case SCE_SQL_COMMENTLINEDOC:
        case SCE_SQL_COMMENTDOCKEYWORD:
            return TokenRole::DocComment;
        case SCE_SQL_NUMBER:
            return TokenRole::Number;
        case SCE_SQL_WORD:
            return TokenRole::Keyword;
        case SCE_SQL_WORD2:
            return TokenRole::KeywordType;
        case SCE_SQL_STRING:
        case SCE_SQL_CHARACTER:
        case SCE_SQL_QUOTEDIDENTIFIER:
        case SCE_SQL_QOPERATOR:
            return TokenRole::String;
        case SCE_SQL_SQLPLUS:
        case SCE_SQL_SQLPLUS_PROMPT:
            return TokenRole::Preprocessor;
        case SCE_SQL_OPERATOR:
            return TokenRole::Operator;
        case SCE_SQL_IDENTIFIER:
            return TokenRole::Identifier;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForRust(int style) {
    switch (style) {
        case SCE_RUST_COMMENTBLOCK:
        case SCE_RUST_COMMENTLINE:
            return TokenRole::Comment;
        case SCE_RUST_COMMENTBLOCKDOC:
        case SCE_RUST_COMMENTLINEDOC:
            return TokenRole::DocComment;
        case SCE_RUST_NUMBER:
            return TokenRole::Number;
        case SCE_RUST_WORD:
            return TokenRole::Keyword;
        case SCE_RUST_WORD2:
            return TokenRole::KeywordType;
        case SCE_RUST_WORD3:
        case SCE_RUST_WORD4:
        case SCE_RUST_WORD5:
        case SCE_RUST_WORD6:
        case SCE_RUST_WORD7:
            return TokenRole::Keyword;
        case SCE_RUST_STRING:
        case SCE_RUST_STRINGR:
        case SCE_RUST_BYTESTRING:
        case SCE_RUST_BYTESTRINGR:
        case SCE_RUST_CSTRING:
        case SCE_RUST_CSTRINGR:
        case SCE_RUST_CHARACTER:
        case SCE_RUST_BYTECHARACTER:
            return TokenRole::String;
        case SCE_RUST_OPERATOR:
            return TokenRole::Operator;
        case SCE_RUST_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_RUST_LIFETIME:
            return TokenRole::Keyword;
        case SCE_RUST_MACRO:
            return TokenRole::Function;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForToml(int style) {
    switch (style) {
        case SCE_TOML_COMMENT:
            return TokenRole::Comment;
        case SCE_TOML_IDENTIFIER:
        case SCE_TOML_KEY:
        case SCE_TOML_ERROR:
            return TokenRole::Identifier;
        case SCE_TOML_KEYWORD:
            return TokenRole::Keyword;
        case SCE_TOML_NUMBER:
        case SCE_TOML_DATETIME:
            return TokenRole::Number;
        case SCE_TOML_TABLE:
            return TokenRole::Class;
        case SCE_TOML_OPERATOR:
            return TokenRole::Operator;
        case SCE_TOML_STRING_SQ:
        case SCE_TOML_STRING_DQ:
        case SCE_TOML_TRIPLE_STRING_SQ:
        case SCE_TOML_TRIPLE_STRING_DQ:
        case SCE_TOML_STRINGEOL:
            return TokenRole::String;
        case SCE_TOML_ESCAPECHAR:
            return TokenRole::Escape;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForIni(int style) {
    switch (style) {
        case SCE_CONF_COMMENT:
            return TokenRole::Comment;
        case SCE_CONF_NUMBER:
        case SCE_CONF_IP:
            return TokenRole::Number;
        case SCE_CONF_IDENTIFIER:
        case SCE_CONF_PARAMETER:
            return TokenRole::Identifier;
        case SCE_CONF_EXTENSION:
            return TokenRole::KeywordType;
        case SCE_CONF_STRING:
            return TokenRole::String;
        case SCE_CONF_OPERATOR:
            return TokenRole::Operator;
        case SCE_CONF_DIRECTIVE:
            return TokenRole::Preprocessor;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForDiff(int style) {
    switch (style) {
        case SCE_DIFF_COMMENT:
            return TokenRole::Comment;
        case SCE_DIFF_COMMAND:
            return TokenRole::Keyword;
        case SCE_DIFF_HEADER:
            return TokenRole::Preprocessor;
        case SCE_DIFF_POSITION:
            return TokenRole::Number;
        default:
            // Added/deleted lines have no token role: VS Code uses diff editor
            // tints there, which is an editor feature, not a syntax token.
            return TokenRole::Default;
    }
}

TokenRole roleForMakefile(int style) {
    switch (style) {
        case SCE_MAKE_COMMENT:
            return TokenRole::Comment;
        case SCE_MAKE_PREPROCESSOR:
            return TokenRole::Preprocessor;
        case SCE_MAKE_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_MAKE_OPERATOR:
            return TokenRole::Operator;
        case SCE_MAKE_TARGET:
            return TokenRole::Function;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForCMake(int style) {
    switch (style) {
        case SCE_CMAKE_COMMENT:
            return TokenRole::Comment;
        case SCE_CMAKE_STRINGDQ:
        case SCE_CMAKE_STRINGLQ:
        case SCE_CMAKE_STRINGRQ:
        case SCE_CMAKE_STRINGVAR:
            return TokenRole::String;
        case SCE_CMAKE_COMMANDS:
            return TokenRole::Function;
        case SCE_CMAKE_PARAMETERS:
        case SCE_CMAKE_USERDEFINED:
            return TokenRole::Identifier;
        case SCE_CMAKE_VARIABLE:
            return TokenRole::Variable;
        case SCE_CMAKE_WHILEDEF:
        case SCE_CMAKE_FOREACHDEF:
        case SCE_CMAKE_IFDEFINEDEF:
        case SCE_CMAKE_MACRODEF:
            return TokenRole::KeywordControl;
        case SCE_CMAKE_NUMBER:
            return TokenRole::Number;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForLua(int style) {
    switch (style) {
        case SCE_LUA_COMMENT:
        case SCE_LUA_COMMENTLINE:
            return TokenRole::Comment;
        case SCE_LUA_COMMENTDOC:
            return TokenRole::DocComment;
        case SCE_LUA_NUMBER:
            return TokenRole::Number;
        case SCE_LUA_WORD:
            return TokenRole::Keyword;
        case SCE_LUA_STRING:
        case SCE_LUA_CHARACTER:
        case SCE_LUA_LITERALSTRING:
        case SCE_LUA_STRINGEOL:
            return TokenRole::String;
        case SCE_LUA_PREPROCESSOR:
            return TokenRole::Preprocessor;
        case SCE_LUA_OPERATOR:
            return TokenRole::Operator;
        case SCE_LUA_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_LUA_WORD2:
        case SCE_LUA_WORD3:
        case SCE_LUA_WORD4:
        case SCE_LUA_WORD5:
        case SCE_LUA_WORD6:
        case SCE_LUA_WORD7:
        case SCE_LUA_WORD8:
            // LexLua word lists 1..7 are the standard library groups.
            return TokenRole::Function;
        case SCE_LUA_LABEL:
            return TokenRole::Keyword;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForRuby(int style) {
    switch (style) {
        case SCE_RB_COMMENTLINE:
        case SCE_RB_POD:
        case SCE_RB_DATASECTION:
            return TokenRole::Comment;
        case SCE_RB_NUMBER:
            return TokenRole::Number;
        case SCE_RB_WORD:
            return TokenRole::Keyword;
        case SCE_RB_CLASSNAME:
        case SCE_RB_MODULE_NAME:
            return TokenRole::Class;
        case SCE_RB_DEFNAME:
            return TokenRole::Function;
        case SCE_RB_OPERATOR:
            return TokenRole::Operator;
        case SCE_RB_IDENTIFIER:
        case SCE_RB_WORD_DEMOTED:
            return TokenRole::Identifier;
        case SCE_RB_GLOBAL:
        case SCE_RB_INSTANCE_VAR:
        case SCE_RB_CLASS_VAR:
            return TokenRole::Variable;
        case SCE_RB_SYMBOL:
            return TokenRole::Constant;
        case SCE_RB_STRING:
        case SCE_RB_CHARACTER:
        case SCE_RB_REGEX:
        case SCE_RB_BACKTICKS:
        case SCE_RB_HERE_DELIM:
        case SCE_RB_HERE_Q:
        case SCE_RB_HERE_QQ:
        case SCE_RB_HERE_QX:
        case SCE_RB_STRING_Q:
        case SCE_RB_STRING_QQ:
        case SCE_RB_STRING_QX:
        case SCE_RB_STRING_QR:
        case SCE_RB_STRING_QW:
        case SCE_RB_STRING_W:
        case SCE_RB_STRING_I:
        case SCE_RB_STRING_QI:
        case SCE_RB_STRING_QS:
            return TokenRole::String;
        case SCE_RB_STDIN:
        case SCE_RB_STDOUT:
        case SCE_RB_STDERR:
            return TokenRole::Constant;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForPerl(int style) {
    switch (style) {
        case SCE_PL_COMMENTLINE:
        case SCE_PL_POD:
        case SCE_PL_DATASECTION:
            return TokenRole::Comment;
        case SCE_PL_NUMBER:
            return TokenRole::Number;
        case SCE_PL_WORD:
            return TokenRole::Keyword;
        case SCE_PL_PREPROCESSOR:
            return TokenRole::Preprocessor;
        case SCE_PL_PUNCTUATION:
        case SCE_PL_OPERATOR:
            return TokenRole::Operator;
        case SCE_PL_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_PL_SCALAR:
        case SCE_PL_ARRAY:
        case SCE_PL_HASH:
        case SCE_PL_VARIABLE_INDEXER:
            return TokenRole::Variable;
        case SCE_PL_SYMBOLTABLE:
        case SCE_PL_SUB_PROTOTYPE:
        case SCE_PL_FORMAT_IDENT:
            return TokenRole::Function;
        case SCE_PL_STRING:
        case SCE_PL_CHARACTER:
        case SCE_PL_REGEX:
        case SCE_PL_REGSUBST:
        case SCE_PL_LONGQUOTE:
        case SCE_PL_BACKTICKS:
        case SCE_PL_HERE_DELIM:
        case SCE_PL_HERE_Q:
        case SCE_PL_HERE_QQ:
        case SCE_PL_HERE_QX:
        case SCE_PL_STRING_Q:
        case SCE_PL_STRING_QQ:
        case SCE_PL_STRING_QX:
        case SCE_PL_STRING_QR:
        case SCE_PL_STRING_QW:
        case SCE_PL_FORMAT:
        case SCE_PL_XLAT:
            return TokenRole::String;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForLatex(int style) {
    switch (style) {
        case SCE_L_COMMAND:
        case SCE_L_TAG:
        case SCE_L_TAG2:
        case SCE_L_SHORTCMD:
            return TokenRole::Keyword;
        case SCE_L_MATH:
        case SCE_L_MATH2:
            return TokenRole::Constant;
        case SCE_L_COMMENT:
        case SCE_L_COMMENT2:
            return TokenRole::Comment;
        case SCE_L_VERBATIM:
            return TokenRole::String;
        case SCE_L_SPECIAL:
            return TokenRole::Operator;
        case SCE_L_CMDOPT:
            return TokenRole::Parameter;
        default:
            return TokenRole::Default;
    }
}

TokenRole roleForDart(int style) {
    switch (style) {
        case SCE_DART_COMMENTLINE:
        case SCE_DART_COMMENTBLOCK:
            return TokenRole::Comment;
        case SCE_DART_COMMENTLINEDOC:
        case SCE_DART_COMMENTBLOCKDOC:
            return TokenRole::DocComment;
        case SCE_DART_STRING_SQ:
        case SCE_DART_STRING_DQ:
        case SCE_DART_TRIPLE_STRING_SQ:
        case SCE_DART_TRIPLE_STRING_DQ:
        case SCE_DART_RAWSTRING_SQ:
        case SCE_DART_RAWSTRING_DQ:
        case SCE_DART_TRIPLE_RAWSTRING_SQ:
        case SCE_DART_TRIPLE_RAWSTRING_DQ:
        case SCE_DART_IDENTIFIER_STRING:
        case SCE_DART_OPERATOR_STRING:
        case SCE_DART_STRINGEOL:
            return TokenRole::String;
        case SCE_DART_ESCAPECHAR:
            return TokenRole::Escape;
        case SCE_DART_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_DART_OPERATOR:
            return TokenRole::Operator;
        case SCE_DART_SYMBOL_IDENTIFIER:
        case SCE_DART_SYMBOL_OPERATOR:
            return TokenRole::Constant;
        case SCE_DART_NUMBER:
            return TokenRole::Number;
        case SCE_DART_KEY:
            return TokenRole::Keyword;
        case SCE_DART_METADATA:
            return TokenRole::Preprocessor;
        case SCE_DART_KW_PRIMARY:
        case SCE_DART_KW_SECONDARY:
        case SCE_DART_KW_TERTIARY:
            return TokenRole::Keyword;
        case SCE_DART_KW_TYPE:
            return TokenRole::KeywordType;
        default:
            return TokenRole::Default;
    }
}

// ---------------------------------------------------------------- the table

#define NC_EXT(name) name, std::size(name)
#define NC_NAMES(name) name, std::size(name)

const LanguageDef kLanguages[] = {
    {LanguageId::PlainText, "plaintext", L"Plain Text", nullptr, nullptr, 0, nullptr, 0, {}, {},
     roleForPlain},
    {LanguageId::C, "c", L"C", "cpp", NC_EXT(kExtC), nullptr, 0,
     {kCKeywords, kCTypes}, {}, roleForCpp, "clangd"},
    {LanguageId::Cpp, "cpp", L"C++", "cpp", NC_EXT(kExtCpp), nullptr, 0,
     {kCppKeywords, kCppTypes}, {}, roleForCpp, "clangd"},
    {LanguageId::CSharp, "csharp", L"C#", "cpp", NC_EXT(kExtCSharp), nullptr, 0,
     {kCSharpKeywords, kCSharpTypes}, {}, roleForCpp},
    {LanguageId::Java, "java", L"Java", "cpp", NC_EXT(kExtJava), nullptr, 0,
     {kJavaKeywords, kJavaTypes}, {}, roleForCpp, "jdtls"},
    {LanguageId::JavaScript, "javascript", L"JavaScript", "cpp", NC_EXT(kExtJavaScript), nullptr,
     0, {kJavaScriptKeywords, kJavaScriptTypes},
     {{"lexer.cpp.backquoted.strings", "2"}}, roleForCpp,
     "typescript-language-server --stdio"},
    {LanguageId::TypeScript, "typescript", L"TypeScript", "cpp", NC_EXT(kExtTypeScript),
     nullptr, 0, {kTypeScriptKeywords, kTypeScriptTypes},
     {{"lexer.cpp.backquoted.strings", "2"}}, roleForCpp,
     "typescript-language-server --stdio"},
    {LanguageId::Go, "go", L"Go", "cpp", NC_EXT(kExtGo), nullptr, 0, {kGoKeywords, kGoTypes},
     {{"lexer.cpp.backquoted.strings", "1"}}, roleForCpp, "gopls"},
    {LanguageId::Python, "python", L"Python", "python", NC_EXT(kExtPython), nullptr, 0,
     {kPythonKeywords, kPythonBuiltins}, {}, roleForPython, "pyright-langserver --stdio"},
    {LanguageId::Json, "json", L"JSON", "json", NC_EXT(kExtJson), nullptr, 0, {kJsonKeywords},
     {}, roleForJson, "vscode-json-language-server --stdio"},
    {LanguageId::Markdown, "markdown", L"Markdown", "markdown", NC_EXT(kExtMarkdown), nullptr, 0,
     {}, {{"lexer.markdown.header.eolfill", "1"}}, roleForMarkdown},
    {LanguageId::Html, "html", L"HTML", "hypertext", NC_EXT(kExtHtml), nullptr, 0, {}, {},
     roleForHtml, "vscode-html-language-server --stdio"},
    {LanguageId::Xml, "xml", L"XML", "xml", NC_EXT(kExtXml), nullptr, 0, {}, {}, roleForHtml},
    {LanguageId::Css, "css", L"CSS", "css", NC_EXT(kExtCss), nullptr, 0, {}, {}, roleForCss,
     "vscode-css-language-server --stdio"},
    {LanguageId::Yaml, "yaml", L"YAML", "yaml", NC_EXT(kExtYaml), nullptr, 0, {kYamlKeywords},
     {}, roleForYaml, "yaml-language-server --stdio"},
    {LanguageId::Shell, "shellscript", L"Shell Script", "bash", NC_EXT(kExtShell), nullptr, 0,
     {kShellKeywords}, {}, roleForShell, "bash-language-server start"},
    {LanguageId::PowerShell, "powershell", L"PowerShell", "powershell", NC_EXT(kExtPowerShell),
     nullptr, 0, {kPowerShellKeywords, kPowerShellCmdlets, kPowerShellAliases, nullptr, nullptr,
                  kPowerShellDoc},
     {}, roleForPowerShell},
    {LanguageId::Batch, "bat", L"Batch", "batch", NC_EXT(kExtBatch), nullptr, 0,
     {kBatchInternal, kBatchExternal}, {}, roleForBatch},
    {LanguageId::Sql, "sql", L"SQL", "sql", NC_EXT(kExtSql), nullptr, 0, {kSqlKeywords, kSqlTypes},
     {}, roleForSql},
    {LanguageId::Rust, "rust", L"Rust", "rust", NC_EXT(kExtRust), nullptr, 0,
     {kRustKeywords, kRustTypes}, {}, roleForRust, "rust-analyzer"},
    {LanguageId::Toml, "toml", L"TOML", "toml", NC_EXT(kExtToml), nullptr, 0, {kTomlKeywords},
     {}, roleForToml, "taplo lsp stdio"},
    {LanguageId::Ini, "ini", L"Ini", "conf", NC_EXT(kExtIni), nullptr, 0, {}, {}, roleForIni},
    {LanguageId::Diff, "diff", L"Diff", "diff", NC_EXT(kExtDiff), nullptr, 0, {}, {}, roleForDiff},
    {LanguageId::Makefile, "makefile", L"Makefile", "makefile", NC_EXT(kExtMakefile),
     NC_NAMES(kNameMakefile), {kMakeDirectives}, {}, roleForMakefile},
    {LanguageId::CMake, "cmake", L"CMake", "cmake", NC_EXT(kExtCMake), NC_NAMES(kNameCMake),
     {kCMakeCommands, kCMakeParameters}, {}, roleForCMake, "cmake-language-server"},
    {LanguageId::Lua, "lua", L"Lua", "lua", NC_EXT(kExtLua), nullptr, 0,
     {kLuaKeywords, kLuaBasic, kLuaLibraries}, {}, roleForLua, "lua-language-server"},
    {LanguageId::Ruby, "ruby", L"Ruby", "ruby", NC_EXT(kExtRuby), NC_NAMES(kNameRuby),
     {kRubyKeywords}, {}, roleForRuby, "solargraph stdio"},
    {LanguageId::Perl, "perl", L"Perl", "perl", NC_EXT(kExtPerl), nullptr, 0, {kPerlKeywords}, {},
     roleForPerl},
    {LanguageId::Php, "php", L"PHP", "phpscript", NC_EXT(kExtPhp), nullptr, 0,
     {nullptr, nullptr, nullptr, nullptr, kPhpKeywords}, {}, roleForHtml,
     "intelephense --stdio"},
    {LanguageId::Latex, "latex", L"LaTeX", "latex", NC_EXT(kExtLatex), nullptr, 0, {}, {},
     roleForLatex},
    {LanguageId::Dart, "dart", L"Dart", "dart", NC_EXT(kExtDart), nullptr, 0,
     {kDartPrimary, kDartSecondary, nullptr, kDartTypes}, {}, roleForDart,
     "dart language-server"},
};

static_assert(std::size(kLanguages) == static_cast<std::size_t>(LanguageId::Count),
              "kLanguages must stay in LanguageId order");

#undef NC_EXT
#undef NC_NAMES

// ------------------------------------------------------- extension languages
//
// Ids past LanguageId::Count are dynamic. The owned strings live in deques so a
// later registration cannot move the storage a LanguageDef points into.
namespace {

std::deque<ExtensionLanguage> g_extensionSpecs;
std::deque<std::wstring> g_extensionDisplays;
std::deque<std::vector<const char *>> g_extensionExtensionPtrs;
std::deque<std::vector<const char *>> g_extensionFileNamePtrs;
std::deque<LanguageDef> g_extensionDefs;
const std::string kNoNode;

std::wstring asciiWide(const std::string &text) {
    // Only used inside messages, and ids/lexer names are ASCII by schema.
    return std::wstring(text.begin(), text.end());
}

TokenRole (*roleForName(const std::string &name))(int) {
    struct Entry {
        const char *name;
        TokenRole (*fn)(int);
    };
    static const Entry kEntries[] = {
        {"plain", roleForPlain},       {"cpp", roleForCpp},       {"python", roleForPython},
        {"json", roleForJson},         {"markdown", roleForMarkdown}, {"html", roleForHtml},
        {"css", roleForCss},           {"yaml", roleForYaml},     {"shell", roleForShell},
        {"powershell", roleForPowerShell}, {"batch", roleForBatch}, {"sql", roleForSql},
        {"rust", roleForRust},         {"toml", roleForToml},     {"ini", roleForIni},
        {"diff", roleForDiff},         {"makefile", roleForMakefile}, {"cmake", roleForCMake},
        {"lua", roleForLua},           {"ruby", roleForRuby},     {"perl", roleForPerl},
        {"php", roleForHtml},          {"latex", roleForLatex},   {"dart", roleForDart},
    };
    for (const Entry &entry : kEntries) {
        if (name == entry.name) return entry.fn;
    }
    return nullptr;
}

}  // namespace (extension-language storage)
}  // namespace

LanguageId registerExtensionLanguage(const ExtensionLanguage &language, std::wstring *error) {
    auto fail = [error](const std::wstring &reason, LanguageId id) {
        if (error) *error = reason;
        return id;
    };
    if (language.vscodeId.empty()) {
        return fail(T(Str::ExtLanguageMissingId), LanguageId::PlainText);
    }
    if (language.lexer.empty()) {
        return fail(T(Str::ExtLanguageMissingLexer), LanguageId::PlainText);
    }

    // The lexer has to be one this binary already links: Lexilla is static, so a
    // new lexer is a C++ change, not a manifest field.
    bool lexerKnown = false;
    for (const LanguageDef &def : kLanguages) {
        if (def.lexer && language.lexer == def.lexer) {
            lexerKnown = true;
            break;
        }
    }
    if (!lexerKnown) {
        wchar_t message[512]{};
        swprintf_s(message, T(Str::LanguageLexerUnknown), asciiWide(language.lexer).c_str());
        return fail(message, LanguageId::PlainText);
    }

    TokenRole (*role)(int) = nullptr;
    if (!language.role.empty()) role = roleForName(language.role);
    if (!role) {
        for (const LanguageDef &def : kLanguages) {
            if (def.lexer && language.lexer == def.lexer && def.roleForStyle) {
                role = def.roleForStyle;
                break;
            }
        }
    }
    if (!role) {
        wchar_t message[512]{};
        swprintf_s(message, T(Str::LanguageMissingRole), asciiWide(language.lexer).c_str());
        return fail(message, LanguageId::PlainText);
    }

    for (const LanguageDef &def : kLanguages) {
        if (language.vscodeId == def.vscodeId) {
            wchar_t message[512]{};
            swprintf_s(message, T(Str::LanguageIdBuiltIn), asciiWide(language.vscodeId).c_str());
            return fail(message, LanguageId::PlainText);
        }
    }
    for (const LanguageDef &def : g_extensionDefs) {
        if (language.vscodeId == def.vscodeId) {
            wchar_t message[512]{};
            swprintf_s(message, T(Str::LanguageIdExtension), asciiWide(language.vscodeId).c_str());
            return fail(message, LanguageId::PlainText);
        }
    }

    auto extensionTaken = [](const std::string &extension) {
        for (const LanguageDef &def : kLanguages) {
            for (std::size_t i = 0; i < def.extensionCount; ++i) {
                if (extension == def.extensions[i]) return true;
            }
        }
        for (const LanguageDef &def : g_extensionDefs) {
            for (std::size_t i = 0; i < def.extensionCount; ++i) {
                if (extension == def.extensions[i]) return true;
            }
        }
        return false;
    };
    for (const std::string &extension : language.extensions) {
        if (extensionTaken(extension)) {
            wchar_t message[512]{};
            swprintf_s(message, T(Str::LanguageExtensionTaken), asciiWide(extension).c_str());
            return fail(message, LanguageId::PlainText);
        }
    }

    g_extensionSpecs.push_back(language);
    const ExtensionLanguage &owned = g_extensionSpecs.back();

    g_extensionDisplays.push_back(asciiWide(language.display.empty() ? language.vscodeId
                                                                     : language.display));

    std::vector<const char *> extensionPtrs;
    extensionPtrs.reserve(owned.extensions.size());
    for (const std::string &extension : owned.extensions) extensionPtrs.push_back(extension.c_str());
    g_extensionExtensionPtrs.push_back(std::move(extensionPtrs));

    std::vector<const char *> fileNamePtrs;
    fileNamePtrs.reserve(owned.filenames.size());
    for (const std::string &name : owned.filenames) fileNamePtrs.push_back(name.c_str());
    g_extensionFileNamePtrs.push_back(std::move(fileNamePtrs));

    LanguageDef def;
    def.id = static_cast<LanguageId>(std::size(kLanguages) + g_extensionDefs.size());
    def.vscodeId = owned.vscodeId.c_str();
    def.display = g_extensionDisplays.back().c_str();
    def.lexer = owned.lexer.c_str();
    def.extensions = g_extensionExtensionPtrs.back().data();
    def.extensionCount = g_extensionExtensionPtrs.back().size();
    def.fileNames = g_extensionFileNamePtrs.back().data();
    def.fileNameCount = g_extensionFileNamePtrs.back().size();
    for (std::size_t i = 0; i < owned.keywords.size() && i < 9; ++i) {
        def.keywords[i] = owned.keywords[i].c_str();
    }
    for (std::size_t i = 0; i < owned.properties.size() && i < 4; ++i) {
        def.properties[i] = LanguageProperty{owned.properties[i].first.c_str(),
                                             owned.properties[i].second.c_str()};
    }
    def.roleForStyle = role;
    def.lspCommand = owned.lspCommand.empty() ? nullptr : owned.lspCommand.c_str();
    def.lineComment = owned.lineComment.empty() ? nullptr : owned.lineComment.c_str();
    def.blockCommentOpen =
        owned.blockCommentOpen.empty() ? nullptr : owned.blockCommentOpen.c_str();
    def.blockCommentClose =
        owned.blockCommentClose.empty() ? nullptr : owned.blockCommentClose.c_str();
    g_extensionDefs.push_back(def);
    return def.id;
}

void clearExtensionLanguages() {
    g_extensionSpecs.clear();
    g_extensionDisplays.clear();
    g_extensionExtensionPtrs.clear();
    g_extensionFileNamePtrs.clear();
    g_extensionDefs.clear();
}

std::size_t extensionLanguageCount() { return g_extensionDefs.size(); }

const std::string &extensionLanguageNode(LanguageId id) {
    const std::size_t index = static_cast<std::size_t>(id);
    if (index < std::size(kLanguages)) return kNoNode;
    const std::size_t dynamic = index - std::size(kLanguages);
    if (dynamic >= g_extensionSpecs.size()) return kNoNode;
    return g_extensionSpecs[dynamic].node;
}

namespace {

std::wstring lowerCase(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return text;
}

std::wstring baseName(const std::wstring &path) {
    const std::size_t slash = path.find_last_of(L"/\\");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool matchesAscii(const std::wstring &text, const char *candidate) {
    if (!candidate) return false;
    std::size_t i = 0;
    for (; i < text.size() && candidate[i]; ++i) {
        if (text[i] != static_cast<wchar_t>(candidate[i])) return false;
    }
    return i == text.size() && candidate[i] == '\0';
}

}  // namespace

const LanguageDef &language(LanguageId id) {
    const std::size_t index = static_cast<std::size_t>(id);
    if (index < std::size(kLanguages)) return kLanguages[index];
    const std::size_t dynamic = index - std::size(kLanguages);
    if (dynamic < g_extensionDefs.size()) return g_extensionDefs[dynamic];
    return kLanguages[0];
}

LanguageId languageIdForPath(const std::wstring &path) {
    const std::wstring name = lowerCase(baseName(path));
    if (name.empty()) return LanguageId::PlainText;

    for (const LanguageDef &def : kLanguages) {
        for (std::size_t i = 0; i < def.fileNameCount; ++i) {
            if (matchesAscii(name, def.fileNames[i])) return def.id;
        }
    }
    for (const LanguageDef &def : g_extensionDefs) {
        for (std::size_t i = 0; i < def.fileNameCount; ++i) {
            if (matchesAscii(name, def.fileNames[i])) return def.id;
        }
    }

    const std::size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return LanguageId::PlainText;
    const std::wstring extension = name.substr(dot + 1);
    for (const LanguageDef &def : kLanguages) {
        for (std::size_t i = 0; i < def.extensionCount; ++i) {
            if (matchesAscii(extension, def.extensions[i])) return def.id;
        }
    }
    // Extensions are matched after the built-ins, so a contributed language can
    // never silently take over a file the editor already knew.
    for (const LanguageDef &def : g_extensionDefs) {
        for (std::size_t i = 0; i < def.extensionCount; ++i) {
            if (matchesAscii(extension, def.extensions[i])) return def.id;
        }
    }
    return LanguageId::PlainText;
}

const LanguageDef &languageForPath(const std::wstring &path) {
    return language(languageIdForPath(path));
}

LanguageId languageIdFromName(const std::string &name) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    for (const LanguageDef &def : kLanguages) {
        if (lower == def.vscodeId) return def.id;
    }
    for (const LanguageDef &def : g_extensionDefs) {
        if (lower == def.vscodeId) return def.id;
    }
    if (lower == "c++") return LanguageId::Cpp;
    if (lower == "c#") return LanguageId::CSharp;
    if (lower == "js" || lower == "jsx") return LanguageId::JavaScript;
    if (lower == "ts" || lower == "tsx") return LanguageId::TypeScript;
    if (lower == "sh") return LanguageId::Shell;
    if (lower == "text" || lower == "plain" || lower == "txt") return LanguageId::PlainText;
    return LanguageId::PlainText;
}

TokenRole roleForStyle(LanguageId id, int style) {
    const LanguageDef &def = language(id);
    return def.roleForStyle ? def.roleForStyle(style) : TokenRole::Default;
}

bool isCppLanguage(LanguageId id) { return id == LanguageId::C || id == LanguageId::Cpp; }

// Comment tokens, taken from each language's `language-configuration.json` in VS
// Code (lineComment / blockComment). A null return means the language has no such
// form, and the editor command reports that instead of inserting a wrong token.
const char *lineCommentToken(LanguageId id) {
    const LanguageDef &def = language(id);
    if (def.lineComment) return def.lineComment;
    switch (id) {
        case LanguageId::C:
        case LanguageId::Cpp:
        case LanguageId::CSharp:
        case LanguageId::Java:
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
        case LanguageId::Go:
        case LanguageId::Rust:
        case LanguageId::Php:
        case LanguageId::Dart:
        case LanguageId::Json:
            return "//";
        case LanguageId::Python:
        case LanguageId::Shell:
        case LanguageId::PowerShell:
        case LanguageId::Ruby:
        case LanguageId::Perl:
        case LanguageId::Yaml:
        case LanguageId::Toml:
        case LanguageId::Makefile:
        case LanguageId::CMake:
            return "#";
        case LanguageId::Sql:
        case LanguageId::Lua:
            return "--";
        case LanguageId::Batch:
            return "REM";
        case LanguageId::Latex:
            return "%";
        case LanguageId::Ini:
            return ";";
        case LanguageId::Css:
        case LanguageId::Html:
        case LanguageId::Xml:
        case LanguageId::Markdown:
        case LanguageId::Diff:
        case LanguageId::PlainText:
        default:
            return nullptr;
    }
}

const char *blockCommentOpen(LanguageId id) {
    const LanguageDef &def = language(id);
    if (def.blockCommentOpen) return def.blockCommentOpen;
    switch (id) {
        case LanguageId::C:
        case LanguageId::Cpp:
        case LanguageId::CSharp:
        case LanguageId::Java:
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
        case LanguageId::Go:
        case LanguageId::Rust:
        case LanguageId::Php:
        case LanguageId::Dart:
        case LanguageId::Css:
        case LanguageId::Sql:
            return "/*";
        case LanguageId::Html:
        case LanguageId::Xml:
        case LanguageId::Markdown:
            return "<!--";
        case LanguageId::Python:
            return "\"\"\"";
        case LanguageId::Lua:
            return "--[[";
        case LanguageId::Batch:
            return "REM";
        default:
            return nullptr;
    }
}

const char *blockCommentClose(LanguageId id) {
    const LanguageDef &def = language(id);
    if (def.blockCommentClose) return def.blockCommentClose;
    switch (id) {
        case LanguageId::C:
        case LanguageId::Cpp:
        case LanguageId::CSharp:
        case LanguageId::Java:
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
        case LanguageId::Go:
        case LanguageId::Rust:
        case LanguageId::Php:
        case LanguageId::Dart:
        case LanguageId::Css:
        case LanguageId::Sql:
            return "*/";
        case LanguageId::Html:
        case LanguageId::Xml:
        case LanguageId::Markdown:
            return "-->";
        case LanguageId::Python:
            return "\"\"\"";
        case LanguageId::Lua:
            return "]]";
        case LanguageId::Batch:
            return "";
        default:
            return nullptr;
    }
}

const char *languageExtraCompletionWords(LanguageId id) {
    switch (id) {
        case LanguageId::Java:
            return "String System Object Integer Long Double Boolean Character Byte Short Float "
                   "Math Arrays Collections List ArrayList LinkedList Map HashMap TreeMap Set "
                   "HashSet TreeSet Queue Deque ArrayDeque Optional Stream Collectors Files "
                   "Path Paths IOException RuntimeException Exception Thread Runnable Scanner "
                   "LocalDate LocalDateTime Duration Instant Objects Comparator Iterator "
                   "Iterable StringBuilder StringBuffer println printf format valueOf parseInt "
                   "parseDouble length size add get put remove contains equals hashCode "
                   "toString isEmpty stream forEach";
        case LanguageId::Python:
            return "os sys json re math random datetime pathlib subprocess collections itertools "
                   "functools typing dataclasses asyncio time logging argparse csv sqlite3 "
                   "unittest threading multiprocessing socket http urllib hashlib base64 "
                   "tempfile shutil glob";
        case LanguageId::JavaScript:
        case LanguageId::TypeScript:
            return "console document window fetch Promise JSON Math Date Array Object String "
                   "Number Boolean Map Set WeakMap WeakSet setTimeout setInterval "
                   "localStorage sessionStorage navigator location history require module "
                   "exports import export";
        case LanguageId::CSharp:
            return "Console Math String List Dictionary IEnumerable Task Exception DateTime "
                   "TimeSpan StringBuilder Array Linq Convert Environment File Path";
        case LanguageId::Go:
            return "fmt os io strings strconv errors context http time sync sort math rand "
                   "bytes bufio encoding json log regexp path filepath";
        case LanguageId::Rust:
            return "Vec String Option Result Box Rc Arc RefCell HashMap HashSet BTreeMap "
                   "BTreeSet println format vec Some None Ok Err";
        case LanguageId::Php:
            return "array count strlen strpos substr str_replace explode implode in_array "
                   "array_map array_filter json_encode json_decode file_get_contents "
                   "preg_match sprintf var_dump isset empty";
        case LanguageId::Shell:
            return "awk sed grep find xargs cut sort uniq head tail tr wc tee basename dirname "
                   "realpath mktemp";
        case LanguageId::Sql:
            return "count sum avg min max coalesce nullif cast convert substring trim upper "
                   "lower now dateadd datediff group_concat";
        default:
            return nullptr;
    }
}

const wchar_t *languageDisplayName(LanguageId id) { return language(id).display; }

std::vector<std::string> sourceFileExtensions() {
    std::vector<std::string> extensions;
    for (const LanguageDef &def : kLanguages) {
        for (std::size_t i = 0; i < def.extensionCount; ++i) {
            extensions.push_back(std::string(".") + def.extensions[i]);
        }
    }
    for (const LanguageDef &def : g_extensionDefs) {
        for (std::size_t i = 0; i < def.extensionCount; ++i) {
            extensions.push_back(std::string(".") + def.extensions[i]);
        }
    }
    return extensions;
}

}  // namespace nc
