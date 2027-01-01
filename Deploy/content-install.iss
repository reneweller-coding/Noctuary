// The sample library in the installer: where it goes, which of its archives are missing, and their download (a file of its
// own since 24.12.2026; Noctuary.iss includes it in [Code], and Tools/library/test_installer_content.py in a small setup,
// to try it).
//
// Since 01.01.2027 the library goes into a folder of the user's choice, on any drive (a user with a small system drive:
// "one cannot choose where it goes"). The choice is a text file, library.folder, beside the packs; the instruments read it
// (Core/include/ambient/LibraryFolder.h), so nobody has to tell them. And the archives are fetched one at a time, each
// unpacked and deleted before the next: what the system drive has to hold in between is one archive, two gigabytes, not
// all of them.
//
// Needs LibDir(Param) before it, the messages DownloadFailed and Content* of Noctuary.iss, ArchiveExtraction=full, the
// components packs\content (the full library) and packs\starter (its small part, one archive; 25.12.2026), the two base
// addresses, and in [Files] content-list.txt and starter-list.txt, twice: dontcopy, and into {app} for the uninstaller.
// The lists are written by Tools/make_content_pack.py.
type
  TArchive = record
    Name, Hash: String;
    Bytes: Int64;
  end;
var
  DownloadPage: TDownloadWizardPage;
  UnpackPage: TExtractionWizardPage;
  LookPage: TOutputProgressWizardPage;   // while the archives are looked for: a slow disk takes a minute over 16,700 files
  FolderPage: TInputDirWizardPage;
  Missing: array of TArchive;   // the archives something is missing of
  ContentLooked: String;        // the list and the folder they were looked for in: another choice is another look
  ContentParts: Integer;        // how many there are
  ContentBytes: Int64;          // what the missing ones weigh

const
  FolderFile = 'library.folder';
  Spare = 200000000;            // what a drive is left with at least

// The list of the library that was chosen; empty with neither. The full one contains the starter.
function ChosenList: String;
begin
  if WizardIsComponentSelected('packs\content') then
    Result := 'content-list.txt'
  else if WizardIsComponentSelected('packs\starter') then
    Result := 'starter-list.txt'
  else
    Result := '';
end;

// The folder a library.folder names; empty without one. Lines with # are for the reader.
function ReadFolderFile(Dir: String): String;
var
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := '';
  if not LoadStringsFromFile(AddBackslash(Dir) + FolderFile, Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
    if (Result = '') and (Copy(Trim(Lines[I]), 1, 1) <> '#') then
      Result := RemoveBackslashUnlessRoot(Trim(Lines[I]));
end;

// What the user has named in Noctuary's own settings: that file is in the user's Documents.
function FolderOfSettings: String;
begin
  Result := ReadFolderFile(GetEnv('USERPROFILE') + '\Documents\Noctuary');
end;

// The folder the library goes to. Somebody who chose the library itself under another name gets that one and no folder
// in it: the page appends "Noctuary" to what is clicked.
function SampleDir: String;
var
  Above: String;
begin
  Result := RemoveBackslashUnlessRoot(Trim(FolderPage.Values[0]));
  Above := ExtractFileDir(Result);
  if not DirExists(Result) and DirExists(AddBackslash(Above) + 'Textures') and
     DirExists(AddBackslash(Above) + 'FieldRecordings') then
    Result := Above;
end;

// Free bytes where a folder is or will be; -1 when nobody can say.
function FreeAt(Dir: String): Int64;
var
  Free, Total: Int64;
begin
  while not DirExists(Dir) and (ExtractFileDir(Dir) <> Dir) do
    Dir := ExtractFileDir(Dir);
  if GetSpaceOnDisk64(Dir, Free, Total) then
    Result := Free
  else
    Result := -1;
end;

// Tenths of a gigabyte, rounded up.
function Gigabytes(Bytes: Int64): String;
begin
  Result := IntToStr((Bytes + 99999999) div 1000000000) + '.' + IntToStr(((Bytes + 99999999) div 100000000) mod 10);
end;

// Looks which archives of the chosen library are missing. The list names each ("=<bytes> <sha256> <archive>") and under it
// its files ("<size> <path>", the size 0 where it does not matter); an archive with a file that is not there, or is not
// that long, is fetched whole. A file counts wherever the instruments will find it: in the folder chosen, beside the
// packs, or in the folder Noctuary's settings name -- so a library that lies half here, half there is not fetched again.
procedure FindMissingContent;
var
  Lines: TArrayOfString;
  Places: array of String;
  I, K, Space: Integer;
  Name: String;
  Archive: TArchive;
  Size, Have: Int64;
  Wanted, Here: Boolean;
begin
  SetArrayLength(Missing, 0);
  ContentLooked := ChosenList + '|' + SampleDir;
  ContentParts := 0;
  ContentBytes := 0;
  Wanted := True;
  Places := [AddBackslash(SampleDir), AddBackslash(LibDir(''))];
  if FolderOfSettings <> '' then begin
    SetArrayLength(Places, 3);
    Places[2] := AddBackslash(FolderOfSettings);
  end;
  ExtractTemporaryFile(ChosenList);
  if not LoadStringsFromFile(ExpandConstant('{tmp}\' + ChosenList), Lines) then
    Log(ChosenList + ' cannot be read');
  for I := 0 to GetArrayLength(Lines) - 1 do begin
    Space := Pos(' ', Lines[I]);
    if Space = 0 then
      Continue;
    Name := Copy(Lines[I], Space + 1, Length(Lines[I]));
    if Lines[I][1] = '=' then begin
      Archive.Bytes := StrToInt64(Copy(Lines[I], 2, Space - 2));
      Space := Pos(' ', Name);
      Archive.Hash := Copy(Name, 1, Space - 1);
      Archive.Name := Copy(Name, Space + 1, Length(Name));
      LookPage.SetProgress(I, GetArrayLength(Lines));
      ContentParts := ContentParts + 1;
      Wanted := False;
    end else if not Wanted then begin
      Size := StrToInt64(Copy(Lines[I], 1, Space - 1));
      StringChangeEx(Name, '/', '\', True);
      Here := False;
      for K := 0 to GetArrayLength(Places) - 1 do
        if not Here and FileSize64(Places[K] + Name, Have) then
          Here := (Size = 0) or (Have = Size);
      if not Here then begin
        Wanted := True;
        SetArrayLength(Missing, GetArrayLength(Missing) + 1);
        Missing[GetArrayLength(Missing) - 1] := Archive;
        ContentBytes := ContentBytes + Archive.Bytes;
      end;
    end;
  end;
  for K := 0 to GetArrayLength(Places) - 1 do
    Log('Sample library looked for in ' + Places[K]);
  Log(Format('Sample library (%s): %d of %d archives missing', [ChosenList, GetArrayLength(Missing), ContentParts]));
end;

procedure LookIfChanged;
begin
  if ContentLooked = ChosenList + '|' + SampleDir then
    Exit;
  LookPage.Show;
  FindMissingContent;
  LookPage.Hide;
end;

procedure InitializeWizard;
var
  Folder: String;
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
  UnpackPage := CreateExtractionPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  UnpackPage.ShowArchiveInsteadOfFile := True;
  LookPage := CreateOutputProgressPage(SetupMessage(msgWizardPreparing), CustomMessage('ContentLook'));
  FolderPage := CreateInputDirPage(wpSelectTasks, CustomMessage('ContentWhere'), CustomMessage('ContentWhereDesc'),
                                   FmtMessage(CustomMessage('ContentWhereText'), ['{#ContentSize}']), True, 'Noctuary');
  FolderPage.Add('');
  // Where it is now: what /LIBRARY= says, what Noctuary's settings say, what an earlier setup was told, beside the packs.
  Folder := ExpandConstant('{param:LIBRARY}');
  if Folder = '' then
    Folder := FolderOfSettings;
  if Folder = '' then
    Folder := ReadFolderFile(LibDir(''));
  if Folder = '' then
    Folder := LibDir('');
  FolderPage.Values[0] := Folder;
end;

// The folder is asked for only when there is something to put into it -- and when there is somebody to ask: Inno looks at
// the folder by itself when the page is left, and would end a silent setup over a drive that is not there today. Without
// the page the library alone fails (FetchArchive), and the rest installs.
function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = FolderPage.ID) and ((ChosenList = '') or WizardSilent);
end;

// The page names the size of the library that was chosen.
procedure CurPageChanged(CurPageID: Integer);
var
  Size: String;
begin
  if CurPageID <> FolderPage.ID then
    Exit;
  if ChosenList = 'starter-list.txt' then
    Size := '{#StarterSize}'
  else
    Size := '{#ContentSize}';
  FolderPage.SubCaptionLabel.Caption := FmtMessage(CustomMessage('ContentWhereText'), [Size]);
end;

// The last page before the installation says where the library goes and how much there is to download.
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo,
                         MemoGroupInfo, MemoTasksInfo: String): String;
var
  Parts: TArrayOfString;
  I: Integer;
begin
  Parts := [MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo];
  Result := '';
  for I := 0 to GetArrayLength(Parts) - 1 do
    if Parts[I] <> '' then
      Result := Result + Parts[I] + NewLine + NewLine;
  if ChosenList <> '' then begin
    LookIfChanged;
    Result := Result + CustomMessage('ContentMemo') + NewLine + Space + SampleDir + NewLine + Space;
    if GetArrayLength(Missing) = 0 then
      Result := Result + CustomMessage('ContentAll')
    else
      Result := Result + FmtMessage(CustomMessage('ContentSome'), [IntToStr(GetArrayLength(Missing)),
                                    IntToStr(ContentParts), Gigabytes(ContentBytes)]);
  end;
end;

// Whether the folder can take the library: it can be made and written to, and the drive has the room -- or the user
// wants it all the same.
function FolderWillDo: Boolean;
var
  Free: Int64;
  Dir, There, Probe: String;
  Writable: Boolean;
begin
  Dir := SampleDir;
  There := Dir;
  while not DirExists(There) and (ExtractFileDir(There) <> There) do
    There := ExtractFileDir(There);
  Probe := AddBackslash(Dir) + 'noctuary-setup.tmp';
  Writable := ForceDirectories(Dir) and SaveStringToFile(Probe, 'x', False);
  DeleteFile(Probe);
  while (Dir <> There) and (ExtractFileDir(Dir) <> Dir) do begin   // nothing has been installed yet
    RemoveDir(Dir);
    Dir := ExtractFileDir(Dir);
  end;
  if not Writable then begin
    MsgBox(FmtMessage(CustomMessage('ContentNoFolder'), [SampleDir]), mbError, MB_OK);
    Result := False;
    Exit;
  end;
  LookIfChanged;
  Free := FreeAt(SampleDir);
  Result := (Free < 0) or (Free >= ContentBytes + Spare) or
            (MsgBox(FmtMessage(CustomMessage('ContentNoRoom'), [SampleDir, Gigabytes(Free), Gigabytes(ContentBytes)]),
                    mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES);
end;

// Fetches what DownloadPage holds. What went wrong, or nothing. Each step has its own except: an exception that leaves a
// "finally" of one procedure does not reach the "except" of another in this language (seen on 01.01.2027: a download that
// had failed went on to be unpacked and counted as done).
function Downloaded: String;
begin
  Result := '';
  DownloadPage.Show;
  try
    DownloadPage.Download;
  except
    Result := GetExceptionMessage;
    if Result = '' then
      Result := '?';
  end;
  DownloadPage.Hide;
end;

// Unpacks what UnpackPage holds. What went wrong, or nothing.
function Unpacked: String;
begin
  Result := '';
  UnpackPage.Show;
  try
    UnpackPage.Extract;
  except
    Result := GetExceptionMessage;
    if Result = '' then
      Result := '?';
  end;
  UnpackPage.Hide;
end;

// One archive: fetched, checked against its hash, unpacked into the library, deleted. What went wrong, or nothing.
function FetchArchive(Archive: TArchive; Number: Integer): String;
var
  Zip, Base, Dir, Part: String;
  Free: Int64;
begin
  Dir := SampleDir;
  Zip := ExpandConstant('{tmp}\') + Archive.Name;
  if ChosenList = 'starter-list.txt' then
    Base := '{#StarterBaseUrl}'
  else
    Base := '{#ContentBaseUrl}';
  if not ForceDirectories(Dir) then begin
    Result := FmtMessage(CustomMessage('ContentNoFolder'), [Dir]);
    Exit;
  end;
  Free := FreeAt(Dir);
  if (Free >= 0) and (Free < Archive.Bytes + Spare) then begin
    Result := FmtMessage(CustomMessage('ContentFull'), [Dir]);
    Exit;
  end;
  Free := FreeAt(ExpandConstant('{tmp}'));
  if (Free >= 0) and (Free < Archive.Bytes + Spare) then begin
    Result := FmtMessage(CustomMessage('ContentFull'), [ExpandConstant('{tmp}')]);
    Exit;
  end;
  Part := FmtMessage(CustomMessage('ContentPart'), [IntToStr(Number), IntToStr(GetArrayLength(Missing)), Dir]);
  DownloadPage.Clear;
  DownloadPage.Add(Base + '/' + Archive.Name, Archive.Name, Archive.Hash);
  DownloadPage.Description := Part;
  Result := Downloaded;
  if Result = '' then begin
    UnpackPage.Clear;
    UnpackPage.Add(Zip, Dir, True);
    UnpackPage.Description := Part;
    Result := Unpacked;
  end;
  DeleteFile(Zip);
end;

// The sample library is up to a hundred gigabytes over somebody else's network, and it is an extra: a download that fails
// must not cost the instrument as well, and one archive that fails not the others. So each is tried three times; a second
// one in a row that does not come ends it, since then it is the line and not the archive. What has arrived stays, and the
// next run of the setup fetches the rest. False: the user stopped it, or wants to stay on the page.
function FetchLibrary: Boolean;
var
  I, Attempt, Failed, InARow: Integer;
  Done: Boolean;
  Fault, LastFault: String;
begin
  Result := True;
  Failed := 0;
  InARow := 0;
  for I := 0 to GetArrayLength(Missing) - 1 do begin
    Done := False;
    for Attempt := 1 to 3 do
      if Result and not Done and (InARow < 2) then begin
        Fault := FetchArchive(Missing[I], I + 1);
        Done := Fault = '';
        if not Done then begin
          LastFault := Fault;
          Log(Format('%s, attempt %d: %s', [Missing[I].Name, Attempt, Fault]));
          if DownloadPage.AbortedByUser or UnpackPage.AbortedByUser then
            Result := False
          else
            Sleep(1000);
        end;
      end;
    if not Result then
      Break;
    if Done then
      InARow := 0
    else begin
      InARow := InARow + 1;
      Failed := Failed + 1;
    end;
  end;
  ContentLooked := '';   // the disk is another now
  if Result and (Failed > 0) then
    Result := SuppressibleMsgBox(FmtMessage(CustomMessage('DownloadFailed'), [IntToStr(Failed), IntToStr(GetArrayLength(Missing)), LastFault]),
                                 mbError, MB_YESNO or MB_DEFBUTTON1, IDYES) = IDYES;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if ChosenList = '' then
    Exit;
  // The library is looked at on the way to the last page, which then says how much is missing.
  if CurPageID = FolderPage.ID then
    Result := FolderWillDo
  else if CurPageID = wpReady then begin
    LookIfChanged;
    if GetArrayLength(Missing) > 0 then
      Result := FetchLibrary;
  end;
end;

// The choice, for the instruments: a file beside the packs, or none for the folder they look in anyway.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Lines: TArrayOfString;
begin
  if (CurStep <> ssPostInstall) or (ChosenList = '') then
    Exit;
  if CompareText(SampleDir, LibDir('')) = 0 then
    DeleteFile(AddBackslash(LibDir('')) + FolderFile)
  else begin
    Lines := ['# Where the setup put Noctuary''s sample library', SampleDir];
    ForceDirectories(LibDir(''));
    if not SaveStringsToUTF8FileWithoutBOM(AddBackslash(LibDir('')) + FolderFile, Lines, False) then
      Log('library.folder could not be written');
  end;
end;

// Takes the library out of the folder that was chosen for it: the files of the two lists and the folders they leave empty,
// nothing else -- the folder is the user's, and may hold more.
procedure RemoveLibraryFrom(Dir: String);
var
  Lists, Lines: TArrayOfString;
  Folders: TStringList;
  I, K: Integer;
  Name: String;
begin
  Folders := TStringList.Create;
  Lists := ['content-list.txt', 'starter-list.txt'];
  for K := 0 to GetArrayLength(Lists) - 1 do
    if LoadStringsFromFile(ExpandConstant('{app}\') + Lists[K], Lines) then
      for I := 0 to GetArrayLength(Lines) - 1 do
        if (Lines[I] <> '') and (Copy(Lines[I], 1, 1) <> '=') then begin
          Name := Copy(Lines[I], Pos(' ', Lines[I]) + 1, Length(Lines[I]));
          StringChangeEx(Name, '/', '\', True);
          DeleteFile(AddBackslash(Dir) + Name);
          Name := ExtractFileDir(Name);
          while (Name <> '') and (Folders.IndexOf(Name) < 0) do begin
            Folders.Add(Name);
            Name := ExtractFileDir(Name);
          end;
        end;
  Folders.Sort;
  for I := Folders.Count - 1 downto 0 do   // an inner folder stands after its outer one
    RemoveDir(AddBackslash(Dir) + Folders[I]);   // goes only when it is empty
  RemoveDir(Dir);
  Folders.Free;
end;

// A library beside the packs goes with them ([UninstallDelete]). One in a folder of the user's own stays unless they say
// otherwise: it is a day's download, and the other instruments play from it. /DELETELIBRARY=yes says it beforehand.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Dir: String;
begin
  if CurUninstallStep <> usUninstall then
    Exit;
  Dir := ReadFolderFile(LibDir(''));
  if (Dir <> '') and DirExists(Dir) then
    if (CompareText(ExpandConstant('{param:DELETELIBRARY|ask}'), 'yes') = 0) or
       (SuppressibleMsgBox(FmtMessage(CustomMessage('ContentDelete'), [Dir]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2,
                           IDNO) = IDYES) then
      RemoveLibraryFrom(Dir);
  DeleteFile(AddBackslash(LibDir('')) + FolderFile);
end;
