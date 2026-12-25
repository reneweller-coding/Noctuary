// The sample library in the installer: which archives are missing, and their download (a file of its own since 24.12.2026;
// Noctuary.iss includes it in [Code], and Tools/library/test_installer_content.py in a small setup, to try it).
//
// Needs LibDir(Param) before it, the messages DownloadFailed and Content* of Noctuary.iss, the components
// packs\content (the full library) and packs\starter (its small part, one archive; 25.12.2026), and in [Files]
// content-files.iss, content-list.txt and starter-list.txt (dontcopy); all lists are written by Tools/make_content_pack.py.
var
  DownloadPage: TDownloadWizardPage;
  LookPage: TOutputProgressWizardPage;   // while the archives are looked for: a slow disk takes a minute over 16,700 files
  ContentOk: Boolean;
  ContentToLoad: TStringList;   // the archives something is missing of
  ContentLooked: String;        // the list they were looked for in: another choice is another list
  ContentParts: Integer;        // how many there are
  ContentBytes: Int64;          // what the missing ones weigh

// Whether an archive has to be fetched.
function ContentWanted(Name: String): Boolean;
begin
  Result := ContentToLoad.IndexOf(Name) >= 0;
end;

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

// Looks which archives of the chosen library are missing. The list names each ("=<bytes> <archive>") and under it its files ("<size> <path>",
// the size 0 where it does not matter); an archive with a file that is not there, or is not that long, is fetched whole.
procedure FindMissingContent;
var
  Lines: TArrayOfString;
  I, Space: Integer;
  Name, Archive, Folder: String;
  Size, Have, Bytes: Int64;
  Wanted: Boolean;
begin
  ContentToLoad.Clear;
  ContentLooked := ChosenList;
  ContentParts := 0;
  ContentBytes := 0;
  Bytes := 0;
  Wanted := True;
  Folder := AddBackslash(LibDir(''));
  ExtractTemporaryFile(ContentLooked);
  if not LoadStringsFromFile(ExpandConstant('{tmp}\' + ContentLooked), Lines) then
    RaiseException(ContentLooked);
  for I := 0 to GetArrayLength(Lines) - 1 do begin
    Space := Pos(' ', Lines[I]);
    if Space = 0 then
      Continue;
    Name := Copy(Lines[I], Space + 1, Length(Lines[I]));
    if Lines[I][1] = '=' then begin
      Archive := Name;
      Bytes := StrToInt64(Copy(Lines[I], 2, Space - 2));
      LookPage.SetProgress(I, GetArrayLength(Lines));
      ContentParts := ContentParts + 1;
      Wanted := False;
    end else if not Wanted then begin
      Size := StrToInt64(Copy(Lines[I], 1, Space - 1));
      StringChangeEx(Name, '/', '\', True);
      if not FileSize64(Folder + Name, Have) or ((Size > 0) and (Have <> Size)) then begin
        Wanted := True;
        ContentToLoad.Add(Archive);
        ContentBytes := ContentBytes + Bytes;
      end;
    end;
  end;
  Log(Format('Sample library (%s) in %s: %d of %d archives missing', [ContentLooked, Folder, ContentToLoad.Count, ContentParts]));
end;

// Which archives to fetch, with their hashes: generated, because both change with the package.
#include "content-code.iss"

// Guards the [Files] lines for the archives. False when the component was not chosen, when the archive's files were here
// already, or when the download did not happen -- there is nothing in {tmp} to unpack then.
function ContentDownloaded(Name: String): Boolean;
begin
  Result := ContentOk and ContentWanted(Name);
end;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
  LookPage := CreateOutputProgressPage(SetupMessage(msgWizardPreparing), CustomMessage('ContentLook'));
  ContentToLoad := TStringList.Create;
  ContentOk := False;
end;

// The last page before the installation says how much there is to download.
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
    if ContentLooked <> ChosenList then
      FindMissingContent;
    Result := Result + CustomMessage('ContentMemo') + NewLine + Space;
    if ContentToLoad.Count = 0 then
      Result := Result + CustomMessage('ContentAll')
    else   // tenths of a gigabyte, rounded up
      Result := Result + FmtMessage(CustomMessage('ContentSome'), [IntToStr(ContentToLoad.Count), IntToStr(ContentParts),
        IntToStr((ContentBytes + 99999999) div 1000000000) + '.' + IntToStr(((ContentBytes + 99999999) div 100000000) mod 10)]);
  end;
end;

// The sample library is up to a hundred gigabytes over somebody else's network, and it is an extra: a
// download that fails must not cost the instrument as well. So it is fetched here, where the
// answer to "it did not work" can be "install the rest anyway" -- which is also what a silent
// install does, since that is the default button. What is here already is not fetched again.
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  // The library is looked at on the way to the last page, which then says how much is missing.
  if (CurPageID = wpSelectTasks) and (ChosenList <> '') then begin
    LookPage.Show;
    try
      FindMissingContent;
    finally
      LookPage.Hide;
    end;
  end;
  if (CurPageID = wpReady) and (ChosenList <> '') then begin
    ContentOk := False;
    if ContentLooked <> ChosenList then
      FindMissingContent;
    if ContentToLoad.Count = 0 then
      Exit;
    DownloadPage.Clear;
    AddContentDownloads(DownloadPage);
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
        ContentOk := True;
      except
        if DownloadPage.AbortedByUser then
          Result := False
        else
          Result := SuppressibleMsgBox(FmtMessage(CustomMessage('DownloadFailed'), [GetExceptionMessage]),
                                       mbError, MB_YESNO or MB_DEFBUTTON1, IDYES) = IDYES;
      end;
    finally
      DownloadPage.Hide;
    end;
  end;
end;
