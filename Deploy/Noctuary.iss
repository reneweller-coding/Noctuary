; Noctuary -- the Windows installer.
;
; Built by Deploy/build_release.ps1, which stages everything under dist/stage first. Nothing in
; here reaches into the build tree: what is in the staging folder is exactly what gets installed,
; so the setup can be looked at before it is run.
;
;   ISCC.exe /DVersion=1.0.0 Deploy\Noctuary.iss
;
; The binaries are linked against the static runtime (AMBIENT_STATIC_RUNTIME), so there is no
; redistributable to chase and no DLL beside the executable: two files and the presets.

#ifndef Version
  #define Version "1.0.0"
#endif
#define AppName "Noctuary"
#define Publisher "Rene Weller"
#define AppURL "https://github.com/reneweller-coding/Noctuary"
#define Stage "..\dist\stage"
; Where the sample library is downloaded from. The archives are release assets; the list that
; names them, with their sizes, hashes and files, is generated (content-list.txt) by
; Tools/make_content_pack.py, because all of it changes with every rebuild of the package.
#ifndef ContentBaseUrl
  ; Only a fallback for a hand-run compile. build_release.ps1 passes the real one
  ; (/DContentBaseUrl=...): the archives live with the release that introduced them, and this
  ; line pointing at a fixed old tag is what produced "Download failed: 404 Not Found".
  #define ContentBaseUrl "https://github.com/reneweller-coding/Noctuary/releases/download/library-v5"
#endif
#define HaveContent FileExists(AddBackslash(SourcePath) + "content-list.txt")
#if HaveContent
  #define ContentSize FileRead(FileOpen(AddBackslash(SourcePath) + "content-size.txt"))
  ; The starter library (25.12.2026, Tools/library/make_starter.py): one archive on a release of its own, with the files
  ; of StarterPresets presets out of all packs. Its size, count and tag are generated beside the others.
  #include "starter-defines.iss"
  #ifndef StarterBaseUrl
    #define StarterBaseUrl "https://github.com/reneweller-coding/Noctuary/releases/download/" + StarterTag
  #endif
#endif

[Setup]
AppId={{7C3B9E14-5A2D-4C88-9E1F-2B6A0D5F3A41}
AppName={#AppName}
AppVersion={#Version}
AppVerName={#AppName} {#Version}
AppPublisher={#Publisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
LicenseFile={#Stage}\LICENSE.txt
OutputDir=..\dist
OutputBaseFilename={#AppName}-{#Version}-Setup
SetupIconFile={#Stage}\logo.ico
UninstallDisplayIcon={app}\Noctuary.exe
UninstallDisplayName={#AppName} {#Version}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern dynamic
; Lets content-install.iss unpack a downloaded .zip ("auto" only looks at [Files], where no archive is named).
ArchiveExtraction=full
; For everybody on the machine by default -- the VST3 belongs in the shared plug-in folder, which
; needs administrator rights. Anyone who does not have them can choose "just for me" in the first
; dialog (or pass /CURRENTUSER) and gets the per-user plug-in folder instead; the instrument looks
; in both. Every path below is an {auto...} one, which is what makes the two modes the same script.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog commandline
; The compiler warns that a per-user folder is written while the default mode is admin. It is
; guarded: the {localappdata} line runs only under "Check: not IsAdminInstallMode", which is the
; per-user mode itself. Silenced knowingly rather than left as noise on every build.
UsedUserAreasWarning=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
VersionInfoVersion={#Version}
VersionInfoCompany={#Publisher}
VersionInfoDescription={#AppName} installer

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.CompStandalone=Standalone application
en.CompVst3=VST3 plug-in (for a DAW)
en.CompPacks=Preset library (60 packs, 15360 presets)
en.CompJourneys=Noctuary Journeys (journeys into WAV, FLAC, Ogg Vorbis or MP3)
en.TypeStarter=Starter library, %1 GB: %2 of the presets complete, from every pack
en.TypeFull=Full library, %1 GB: all presets complete
en.CompStarter=Starter library (%1 GB): all recordings, wavetables and rooms of %2 presets, some from each of the 60 packs. The other presets are listed dimmed and play without what is missing; the full library can be fetched any time by running this setup again.
en.CompContent=Full library (%1 GB): all recordings, wavetables and rooms of all 15360 presets, in 59 archives. It contains the starter library; archives that are here completely are not downloaded again.
en.ContentMemo=Sample library:
en.ContentLook=Looking which parts of the sample library are here already.
en.ContentAll=all archives are here, nothing to download
en.ContentSome=to download: %1 of %2 archives, %3 GB
en.ContentWhere=Where should the sample library go?
en.ContentWhereDesc=Any folder on any drive. Noctuary, Empyrean and Zodiacal find it there by themselves.
en.ContentWhereText=The library takes %1 GB in this folder. While it is fetched, the system drive has to hold one archive at a time, 2 GB at most.%n%nA library that is on this computer already can be moved to another folder first: move the folders Textures, FieldRecordings, Wavetables, Impulses and Archive together, then choose their new folder here, and nothing of it is fetched again.
en.ContentNoFolder=The sample library cannot go to this folder, it cannot be written to:%n%n%1
en.ContentNoRoom=There is not enough room for the sample library in%n%n%1%n%n%2 GB are free, %3 GB are still to be fetched. What fits would be fetched, and the rest when this setup is run again.%n%nUse this folder all the same?
en.ContentFull=no room left in %1
en.ContentPart=Archive %1 of %2, into %3
en.ContentDelete=Delete the sample library as well?%n%n%1%n%nOnly the files that came with Noctuary's library are deleted, nothing else in that folder. Empyrean and Zodiacal play from this library too.
en.TaskDesktop=Create a desktop shortcut
en.DownloadFailed=%1 of the sample library's %2 archives did not arrive:%n%n%3%n%nThose that did are in place. Everything else installs and works without the rest; the 256 built-in presets need no sample, and in the others the sources whose recordings are missing stay silent. Run this setup again to fetch what is missing, or unpack the archives into the library's folder by hand.%n%nInstall without the missing part?
en.NoAvx2=This processor reports no AVX2 support.%n%nNoctuary is built for AVX2, which every x86-64 processor since 2013 has. Without it, it will not start.%n%nInstall anyway?
de.CompStandalone=Eigenstaendiges Programm
de.CompVst3=VST3-Plugin (fuer eine DAW)
de.CompPacks=Preset-Bibliothek (60 Pakete, 15360 Presets)
de.CompJourneys=Noctuary Journeys (Journeys als WAV, FLAC, Ogg Vorbis oder MP3)
de.TypeStarter=Starter-Bibliothek, %1 GB: %2 der Presets vollstaendig, aus jedem Paket
de.TypeFull=Ganze Bibliothek, %1 GB: alle Presets vollstaendig
de.CompStarter=Starter-Bibliothek (%1 GB): alle Aufnahmen, Wavetables und Raeume von %2 Presets, einige aus jedem der 60 Pakete. Die uebrigen Presets stehen blasser in der Liste und spielen ohne das, was fehlt; die ganze Bibliothek laesst sich jederzeit mit diesem Setup nachladen.
de.CompContent=Ganze Bibliothek (%1 GB): alle Aufnahmen, Wavetables und Raeume aller 15360 Presets, in 59 Archiven. Sie enthaelt die Starter-Bibliothek; vollstaendig vorhandene Archive werden nicht noch einmal geladen.
de.ContentMemo=Sample-Bibliothek:
de.ContentLook=Es wird nachgesehen, welche Teile der Sample-Bibliothek schon vorhanden sind.
de.ContentAll=alle Archive sind vorhanden, nichts zu laden
de.ContentSome=zu laden: %1 von %2 Archiven, %3 GB
de.ContentWhere=Wohin soll die Sample-Bibliothek?
de.ContentWhereDesc=Ein beliebiger Ordner auf einem beliebigen Laufwerk. Noctuary, Empyrean und Zodiacal finden sie dort von selbst.
de.ContentWhereText=Die Bibliothek braucht in diesem Ordner %1 GB. Waehrend sie geladen wird, liegt auf dem Systemlaufwerk immer nur ein Archiv, hoechstens 2 GB.%n%nEine schon vorhandene Bibliothek kann man vorher in einen anderen Ordner verschieben: die Ordner Textures, FieldRecordings, Wavetables, Impulses und Archive zusammen verschieben und dann hier ihren neuen Ordner waehlen; davon wird nichts noch einmal geladen.
de.ContentNoFolder=Die Sample-Bibliothek kann nicht in diesen Ordner, in ihn laesst sich nicht schreiben:%n%n%1
de.ContentNoRoom=Fuer die Sample-Bibliothek ist nicht genug Platz in%n%n%1%n%n%2 GB sind frei, %3 GB sind noch zu laden. Geladen wuerde, was hineinpasst, und der Rest, wenn dieses Setup noch einmal laeuft.%n%nDiesen Ordner trotzdem nehmen?
de.ContentFull=kein Platz mehr in %1
de.ContentPart=Archiv %1 von %2, nach %3
de.ContentDelete=Auch die Sample-Bibliothek loeschen?%n%n%1%n%nGeloescht werden nur die Dateien, die zu Noctuarys Bibliothek gehoeren, sonst nichts in diesem Ordner. Auch Empyrean und Zodiacal spielen aus dieser Bibliothek.
de.TaskDesktop=Verknuepfung auf dem Desktop anlegen
de.DownloadFailed=%1 der %2 Archive der Sample-Bibliothek sind nicht angekommen:%n%n%3%n%nDie anderen sind an ihrem Platz. Alles uebrige wird installiert und funktioniert auch ohne den Rest; die 256 eingebauten Presets brauchen kein Sample, und in den uebrigen bleiben die Quellen stumm, deren Aufnahmen fehlen. Was fehlt, laedt dieses Setup nach, wenn es noch einmal laeuft, oder man entpackt die Archive von Hand in den Ordner der Bibliothek.%n%nOhne den fehlenden Teil installieren?
de.NoAvx2=Dieser Prozessor meldet keine AVX2-Unterstuetzung.%n%nNoctuary ist fuer AVX2 gebaut, das jeder x86-64-Prozessor seit 2013 hat. Ohne AVX2 startet es nicht.%n%nTrotzdem installieren?

[Types]
#if HaveContent
; The first is what a new installation gets, a silent one as well; an existing one keeps the type and the components it
; was set up with (its "full" is still the full library).
Name: "starter"; Description: "{cm:TypeStarter,{#StarterSize},{#StarterPresets}}"
Name: "full"; Description: "{cm:TypeFull,{#ContentSize}}"
#else
Name: "full"; Description: "{code:FullTypeName}"
#endif
Name: "custom"; Description: "{code:CustomTypeName}"; Flags: iscustom

[Components]
#if HaveContent
  #define Every "starter full custom"
#else
  #define Every "full custom"
#endif
Name: "standalone"; Description: "{cm:CompStandalone}"; Types: {#Every}; Flags: fixed
Name: "vst3";       Description: "{cm:CompVst3}";       Types: {#Every}
Name: "packs";      Description: "{cm:CompPacks}";      Types: {#Every}
Name: "journeys";   Description: "{cm:CompJourneys}";   Types: {#Every}
#if HaveContent
; The presets name their samples by relative path, so the sample library only makes sense
; alongside the packs -- hence "packs" is a dependency, not just a suggestion.
; With both ticked by hand the full library is fetched, which contains the starter; ticking the packs ticks the starter
; alone, so that nobody fetches a hundred gigabytes by a click on something else.
Name: "packs\starter"; Description: "{cm:CompStarter,{#StarterSize},{#StarterPresets}}"; Types: starter
Name: "packs\content"; Description: "{cm:CompContent,{#ContentSize}}"; Types: full; Flags: dontinheritcheck
#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:TaskDesktop}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked; Components: standalone

[Files]
Source: "{#Stage}\Noctuary.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "{#Stage}\LICENSE.txt";      DestDir: "{app}"; Components: standalone; Flags: ignoreversion
; Noctuary Journeys, the render app: it reads the packs and the journeys where the instrument reads them.
Source: "{#Stage}\NoctuaryJourneys.exe"; DestDir: "{app}"; Components: journeys; Flags: ignoreversion
Source: "{#Stage}\README.txt";       DestDir: "{app}"; Components: standalone; Flags: ignoreversion isreadme
; The manual, so it is on the machine rather than only on a web page somewhere.
Source: "{#Stage}\Noctuary-Manual.pdf"; DestDir: "{app}"; Components: standalone;     Flags: ignoreversion skipifsourcedoesntexist
; The VST3 is a bundle: a folder that the host reads as one plug-in.
Source: "{#Stage}\Noctuary.vst3\*"; DestDir: "{autocf}\VST3\Noctuary.vst3"; \
    Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
; Packs go into a folder of the installer's own -- machine-wide or, for an install without
; administrator rights, per user -- so that removing them again can never take a pack the user put
; there themselves along with it. The instrument reads both of these as well as each user's own
; Documents\Noctuary\Packs (see Core/src/PresetPacks.cpp).
Source: "{#Stage}\Packs\*.ambientpack"; DestDir: "{code:LibDir}\Packs"; \
    Components: packs; Flags: ignoreversion
; The library's stamp (20.11.2026): the program compares it with the one it was built with.
Source: "{#Stage}\Packs\library.stamp"; DestDir: "{code:LibDir}\Packs"; \
    Components: packs; Flags: ignoreversion skipifsourcedoesntexist
; The journey templates (presets in a row, Core/include/ambient/Journey.h), beside the packs;
; the player's own go to Documents\Noctuary\Journeys and are never touched.
Source: "{#Stage}\Journeys\*.journey"; DestDir: "{code:LibDir}\Journeys"; \
    Components: packs; Flags: ignoreversion skipifsourcedoesntexist
#if HaveContent
; The sample library is fetched by the [Code] section below (which can survive a failure), one archive after the
; other, each checked against its hash on the way in and unpacked into the folder the user chose -- the archives hold
; Textures\, FieldRecordings\, Wavetables\, Impulses\ and Archive\ (the recordings the near layer plays), which is
; exactly what the packs' and the near bank's relative paths expect; beside the packs or where library.folder says.
; These lists say what the archives hold, for the look at what is here already (content-install.iss) -- and once more
; beside the program, for the uninstaller, which takes exactly these files out of a folder of the user's.
Source: "content-list.txt"; Flags: dontcopy
Source: "starter-list.txt"; Flags: dontcopy
Source: "content-list.txt"; DestDir: "{app}"; Components: packs\content packs\starter; Flags: ignoreversion
Source: "starter-list.txt"; DestDir: "{app}"; Components: packs\content packs\starter; Flags: ignoreversion
#endif

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\Noctuary.exe"; Components: standalone
Name: "{group}\Manual"; Filename: "{app}\Noctuary-Manual.pdf"; Components: standalone;     Check: FileExists(ExpandConstant('{app}\Noctuary-Manual.pdf'))
Name: "{group}\Noctuary Journeys"; Filename: "{app}\NoctuaryJourneys.exe"; Components: journeys
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\Noctuary.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Noctuary.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; \
    Flags: nowait postinstall skipifsilent; Components: standalone

[UninstallDelete]
; The plug-in bundle and the pack folders are ones the installer made; what a user put in their
; own Documents is theirs and is never touched. A sample library in a folder of the user's choice is
; asked about (content-install.iss).
Type: filesandordirs; Name: "{autocf}\VST3\Noctuary.vst3"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Packs"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Textures"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\FieldRecordings"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Wavetables"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Impulses"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Archive"
Type: filesandordirs; Name: "{commonappdata}\Noctuary\Journeys"
Type: files;          Name: "{commonappdata}\Noctuary\library.folder"
Type: dirifempty;     Name: "{commonappdata}\Noctuary"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Packs"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Textures"
Type: filesandordirs; Name: "{localappdata}\Noctuary\FieldRecordings"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Wavetables"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Impulses"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Archive"
Type: filesandordirs; Name: "{localappdata}\Noctuary\Journeys"
Type: files;          Name: "{localappdata}\Noctuary\library.folder"
Type: dirifempty;     Name: "{localappdata}\Noctuary"

[Code]
// Where the preset packs and their samples live: one folder, machine-wide or per user, so that
// the relative paths inside the packs ("../Textures/x.wav") land where they are looked for. What
// actually arrives there is "x.flac" -- the same audio at half the download -- and the synth looks
// for the FLAC beside the name a pack gives, so both spellings work. Never the user's own
// Documents\Noctuary, which is theirs and must survive an uninstall.
function LibDir(Param: String): String;
begin
  if IsAdminInstallMode then
    Result := ExpandConstant('{commonappdata}\Noctuary')
  else
    Result := ExpandConstant('{localappdata}\Noctuary');
end;

#if HaveContent
// The sample library: which of its archives are missing, and their download.
#include "content-install.iss"
#endif

// AVX2 is a hard requirement of the shipped binaries, and a processor without it does not fail
// gracefully -- it takes an illegal instruction and dies with no explanation at all. Asked here,
// where there is still somewhere to say it. Answered rather than enforced: the query is a Windows
// feature flag, and being told "no" by an old Windows is not the same as the processor lacking it.
function IsProcessorFeaturePresent(Feature: DWord): Boolean;
  external 'IsProcessorFeaturePresent@kernel32.dll stdcall';

function InitializeSetup(): Boolean;
begin
  Result := True;
  if not IsProcessorFeaturePresent(40) then                    // PF_AVX2_INSTRUCTIONS_AVAILABLE
    Result := MsgBox(CustomMessage('NoAvx2'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
end;

function FullTypeName(Param: String): String;
begin
  if ActiveLanguage = 'de' then Result := 'Vollstaendig' else Result := 'Full installation';
end;

function CustomTypeName(Param: String): String;
begin
  if ActiveLanguage = 'de' then Result := 'Benutzerdefiniert' else Result := 'Custom installation';
end;
