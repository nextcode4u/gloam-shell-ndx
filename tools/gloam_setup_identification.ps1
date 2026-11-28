# SPDX-License-Identifier: GPL-3.0-or-later
$script:GloamDatRecords = @{}
$script:GloamDatAttempts = @{}
function Initialize-GloamDat {
    if (-not ('GloamDat' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'gloam-dat.cs') -ReferencedAssemblies @('System.dll','System.Core.dll','System.Xml.dll','System.IO.Compression.dll') }
}
function Get-GloamDatFolder([string]$Cache, [string]$System) {
    if (-not $GloamArtworkSystems.Contains($System) -or $System -in @('Automatic by folder','Nintendo DS (GameTDB ID)')) { throw 'Choose a specific system for DAT identification.' }
    $hash=[Security.Cryptography.SHA256]::Create()
    try { $key=([BitConverter]::ToString($hash.ComputeHash([Text.Encoding]::UTF8.GetBytes($System)))).Replace('-','').ToLowerInvariant() }
    finally { $hash.Dispose() }
    return Join-Path $Cache $key
}
function Import-GloamDat([string]$Cache, [string]$System, [string]$Source) {
    Initialize-GloamDat
    $entries=[GloamDat]::Read($Source) # Validate before adding to the active cache.
    $folder=Get-GloamDatFolder $Cache $System
    [IO.Directory]::CreateDirectory($folder) | Out-Null
    $hash=Get-GloamHash $Source
    $target=Join-Path $folder ($hash+'.dat')
    [IO.File]::Copy($Source,$target,$true)
    [IO.File]::WriteAllText(($target+'.source.txt'),[IO.Path]::GetFileName($Source),[Text.UTF8Encoding]::new($false))
    return $entries.Length
}
function Receive-GloamDat([string]$Cache, [string]$System, [ValidateSet('no-intro','tosec','fbneo-split')][string]$Collection) {
    Initialize-GloamDat
    $folder=Get-GloamDatFolder $Cache $System
    [IO.Directory]::CreateDirectory($folder) | Out-Null
    if ($Collection -eq 'fbneo-split' -and $System -ne 'SNK - Neo Geo') { throw 'Arcade set metadata is only used for Neo Geo.' }
    $name=if ($Collection -eq 'fbneo-split') { 'FBNeo - Arcade Games' } else { $System }
    $url='https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/'+$Collection+'/'+[Uri]::EscapeDataString($name)+'.dat'
    $request=[Net.HttpWebRequest]::Create($url)
    $request.UserAgent='Gloam-Setup DAT identification'; $request.Timeout=15000; $request.ReadWriteTimeout=15000; $request.AllowAutoRedirect=$false
    [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
    $response=$request.GetResponse()
    $temporary=Join-Path $folder ([Guid]::NewGuid().ToString('N')+'.tmp')
    try {
        if ([int]$response.StatusCode -ne 200 -or $response.ContentLength -gt 32MB) { throw 'Unexpected or oversized DAT response.' }
        $inputStream=$response.GetResponseStream(); $output=[IO.File]::Create($temporary)
        try {
            $buffer=[byte[]]::new(65536); $watch=[Diagnostics.Stopwatch]::StartNew()
            while (($read=$inputStream.Read($buffer,0,$buffer.Length)) -gt 0) {
                if ($output.Length+$read -gt 32MB -or $watch.Elapsed.TotalSeconds -gt 60) { throw 'DAT download exceeded its size/time limit.' }
                $output.Write($buffer,0,$read)
            }
        } finally { $output.Dispose(); $inputStream.Dispose() }
        $count=([GloamDat]::Read($temporary)).Length
        $target=Join-Path $folder 'libretro.dat'
        if (Test-Path -LiteralPath $target) { [IO.File]::Replace($temporary,$target,[NullString]::Value) } else { [IO.File]::Move($temporary,$target) }
        [IO.File]::WriteAllText(($target+'.source.txt'),$url+"`nMetadata source: libretro-database; see upstream notices. Downloaded on demand, not bundled.",[Text.UTF8Encoding]::new($false))
        return $count
    } finally { $response.Close(); if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary } }
}
function Update-GloamDat([string]$Cache, [string]$System) {
    $collections=if ($System -eq 'SNK - Neo Geo') { @('fbneo-split') } else { @('no-intro','tosec') }
    foreach ($collection in $collections) {
        try { return Receive-GloamDat $Cache $System $collection }
        catch {
            $cause=$_.Exception
            while ($cause.InnerException) { $cause=$cause.InnerException }
            if ($cause -is [Net.WebException] -and $cause.Response -and [int]$cause.Response.StatusCode -eq 404) {
                $cause.Response.Close()
                continue
            }
            throw # Keep the old cache on timeout, invalid data or other failures.
        }
    }
    throw 'No Libretro No-Intro or TOSEC DAT is available for this system. Import a matching DAT instead.'
}
function Find-GloamDatNames([string]$Root, [string]$Content, [string]$System, [string]$Cache, [string]$ArchiveMember="") {
    Initialize-GloamDat
    $folder=Get-GloamDatFolder $Cache $System
    if (-not (Test-Path -LiteralPath $folder -PathType Container)) { return }
    $files=@(Get-ChildItem -LiteralPath $folder -Filter '*.dat' -File | Sort-Object @{Expression={if ($_.Name -eq 'libretro.dat') {0} else {1}}},Name)
    if (-not $files.Count) { return }
    if ($System -eq 'SNK - Neo Geo' -and [IO.Path]::GetExtension($Content) -eq '.neo') {
        $stream=[IO.File]::OpenRead((Get-GloamPath $Root $Content))
        try {
            $header=[byte[]]::new(44)
            if ($stream.Read($header,0,44) -eq 44 -and [BitConverter]::ToUInt32($header,0) -eq 0x7e0116e0) {
                $set=[Text.Encoding]::ASCII.GetString($header,28,16).TrimEnd([char]0)
                if ($set -cmatch '^[a-z0-9_+-]{1,16}$') {
                    $found=$false
                    foreach ($file in $files) {
                        foreach ($entry in [GloamDat]::Read($file.FullName)) {
                            if ($entry.RomName -and [IO.Path]::GetExtension($entry.RomName) -eq '.zip' -and [IO.Path]::GetFileNameWithoutExtension($entry.RomName) -ceq $set) {
                                $found=$true
                                [pscustomobject]@{Name=$entry.Name;Method='NeoDS set name (not a checksum match)';Source='Arcade DAT'}
                            }
                        }
                    }
                    if ($found) { return }
                }
            }
        } finally { $stream.Dispose() }
    }
    $fingerprints=[GloamDat]::Identify((Get-GloamPath $Root $Content),$ArchiveMember)
    foreach ($file in $files) {
        $key=$file.FullName+'|'+$file.Length+'|'+$file.LastWriteTimeUtc.Ticks
        if (-not $script:GloamDatRecords.ContainsKey($key)) {
            try { $index=[GloamDatIndex]::new([GloamDat]::Read($file.FullName)) }
            catch { Write-Host ('Skipping invalid DAT '+$file.Name+': '+$_.Exception.Message); continue }
            # Bound retained metadata when a batch crosses many systems/imports.
            if ($script:GloamDatRecords.Count -ge 2) { $script:GloamDatRecords.Clear() }
            $script:GloamDatRecords[$key]=$index
        }
        foreach ($fingerprint in $fingerprints) {
            foreach ($entry in $script:GloamDatRecords[$key].Find($fingerprint)) {
                $method=[GloamDat]::Match($entry,$fingerprint)
                if (-not $method) { continue }
                $source=if ($file.Name -eq 'libretro.dat') { 'Libretro DAT' } else { 'Imported DAT' }
                $note=$file.FullName+'.source.txt'
                if ($file.Name -eq 'libretro.dat' -and (Test-Path -LiteralPath $note) -and (Get-Item -LiteralPath $note).Length -lt 4096 -and [IO.File]::ReadAllText($note).Contains('/tosec/')) { $source='Libretro TOSEC DAT' }
                if ($fingerprint.Description -ne 'Complete file') { $method += "; " + $fingerprint.Description }
                [pscustomobject]@{ Name=$entry.Name; Method=$method; Source=$source }
            }
        }
    }
}

function Get-GloamCatalogArtworkUrl([string]$System, [string]$Name) {
    $repository=Get-GloamCoverRepository $System
    return 'https://raw.githubusercontent.com/libretro-thumbnails/'+[Uri]::EscapeDataString($repository.Name)+'/'+$repository.Branch+'/Named_Boxarts/'+[Uri]::EscapeDataString($Name+'.png')
}
function Get-GloamIdentifiedCover([string]$Root, [string]$Content, [string]$System, [string]$Name, [string]$Region, [bool]$UseDat, [string]$Cache, [string]$ArchiveMember="", [string]$IdentityChoice="") {
    $system=Resolve-GloamArtworkSystem $Content $System
    if ($IdentityChoice) {
        $choiceSystem=if ($system -eq 'Nintendo DS (GameTDB ID)') { 'Nintendo - Nintendo DS' } else { $system }
        $url=Get-GloamCatalogArtworkUrl $choiceSystem $IdentityChoice
        return [pscustomobject]@{Bytes=(Get-GloamArtworkDownload $url);Url=$url;Identification='User-selected title (review)';Name=$IdentityChoice}
    }
    if ($system -eq 'Nintendo DS (GameTDB ID)') {
        try {
            $url=Get-GloamArtworkUrl $Root $Content $system $Name $Region
            $bytes=Get-GloamArtworkDownload $url
            return [pscustomobject]@{ Bytes=$bytes; Url=$url; Identification='DS header ID'; Name=$Name }
        } catch { $system='Nintendo - Nintendo DS' }
    }
    $candidates=[Collections.Generic.List[object]]::new()
    $note='Filename match (review)'
    if ($UseDat) {
        $folder=Get-GloamDatFolder $Cache $system
        $target=Join-Path $folder 'libretro.dat'
        if (-not (Test-Path -LiteralPath $target) -and -not $script:GloamDatAttempts.ContainsKey($folder)) {
            $script:GloamDatAttempts[$folder]=$true
            try { Update-GloamDat $Cache $system | Out-Null }
            catch { Write-Host ('DAT download unavailable for '+$system+': '+$_.Exception.Message) }
        }
        try {
            $matches=@(Find-GloamDatNames $Root $Content $system $Cache $ArchiveMember)
            # Prefer stronger matches. CRC-only aliases cannot resolve a collision.
            $strong=@($matches | Where-Object { $_.Method -notlike 'CRC32*' })
            if ($strong.Count) { $matches=$strong }
            $names=@($matches | ForEach-Object Name | Sort-Object -Unique)
            if ($names.Count -gt 1) {
                $error=[InvalidOperationException]::new('Multiple DAT title matches. Select a title in the artwork chooser before downloading.')
                $error.Data['Choices']=$names
                throw $error
            }
            foreach ($match in $matches | Select-Object -First 8) {
                $candidates.Add([pscustomobject]@{ Name=$match.Name; Method=($match.Method+' / '+$match.Source) })
            }
            if (-not $matches.Count -and $note -eq 'Filename match (review)') { $note='Filename match; no DAT identification' }
        } catch { if ($_.Exception.Data.Contains('Choices')) { throw }; $note='Filename match; DAT unavailable'; Write-Host $_.Exception.Message }
    }
    $candidates.Add([pscustomobject]@{ Name=$Name; Method=$note })
    $catalog=$null
    try { $catalog=Get-GloamCoverCatalog $system $Cache }
    catch { if ($_.Exception -is [OperationCanceledException]) { throw }; $script:GloamCoverCatalogs[(Get-GloamDatFolder $Cache $system)]=$null; Write-Host ('Artwork catalog unavailable: '+$_.Exception.Message) }
    $seen=@{}; $last='No candidate names.'
    foreach ($candidate in $candidates) {
        Assert-GloamArtworkActive
        if ($null -ne $catalog) {
            $available=@(Find-GloamCatalogCoverNames $catalog $candidate.Name)
            if (-not $available.Count) { continue }
            if ($available[0] -cne $candidate.Name) { $candidate=[pscustomobject]@{Name=$available[0];Method=($candidate.Method+' / title catalog match; artwork region/revision may differ')} }
        }
        $url=if ($null -ne $catalog) {
            Get-GloamCatalogArtworkUrl $system $candidate.Name
        } else { Get-GloamArtworkUrl $Root $Content $system $candidate.Name $Region }
        if ($seen.ContainsKey($url)) { continue }; $seen[$url]=$true
        try {
            $bytes=Get-GloamArtworkDownload $url
            return [pscustomobject]@{ Bytes=$bytes; Url=$url; Identification=$candidate.Method; Name=$candidate.Name }
        } catch { $last=$_.Exception.Message }
        finally { Start-Sleep -Milliseconds 500 }
    }
    $identity=if ($candidates.Count -gt 1) { 'DAT identified the file, but no cover was found at the checked names.' } else { 'No cover found; try another DAT, exact title or image URL.' }
    throw ($identity+' '+$last)
}

# Cache a platform's available box-art names once rather than probing every
# spelling/region against the image server for each ROM in a large collection.
$script:GloamCoverCatalogs = @{}
function Get-GloamCoverRepository([string]$System) {
    if ($System -eq 'Atari - 8-bit Family') { return @{Name='Atari_-_8-bit';Branch='main'} }
    return @{Name=$System.Replace(' ','_');Branch='master'}
}
function Read-GloamCoverTree([string]$Repository, [string]$Revision) {
    $url='https://api.github.com/repos/libretro-thumbnails/'+[Uri]::EscapeDataString($Repository)+'/git/trees/'+[Uri]::EscapeDataString($Revision)
    $request=[Net.HttpWebRequest]::Create($url)
    $request.UserAgent='Gloam-Setup artwork catalog'; $request.Timeout=15000; $request.ReadWriteTimeout=15000
    $request.AllowAutoRedirect=$false
    [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
    $response=$request.GetResponse()
    try {
        if ([int]$response.StatusCode -ne 200 -or $response.ContentLength -gt 32MB) { throw 'Unexpected or oversized artwork catalog.' }
        $inputStream=$response.GetResponseStream(); $output=[IO.MemoryStream]::new()
        try {
            $buffer=[byte[]]::new(65536); $watch=[Diagnostics.Stopwatch]::StartNew()
            while (($read=$inputStream.Read($buffer,0,$buffer.Length)) -gt 0) {
                Assert-GloamArtworkActive
                if ($output.Length+$read -gt 32MB -or $watch.Elapsed.TotalSeconds -gt 60) { throw 'Artwork catalog exceeded its size/time limit.' }
                $output.Write($buffer,0,$read)
            }
            $data=[Text.Encoding]::UTF8.GetString($output.ToArray()) | ConvertFrom-Json
            if ($data.truncated -or -not $data.tree) { throw 'Incomplete artwork catalog.' }
            return $data
        } finally { $inputStream.Dispose(); $output.Dispose() }
    } finally { $response.Close() }
}
function Get-GloamCoverCatalog([string]$System, [string]$Cache) {
    $folder=Get-GloamDatFolder $Cache $System
    if ($script:GloamCoverCatalogs.ContainsKey($folder)) { return $script:GloamCoverCatalogs[$folder] }
    $path=Join-Path $folder 'boxart-names.json'
    $names=@()
    if ([IO.File]::Exists($path) -and ([IO.FileInfo]::new($path)).Length -lt 8MB) {
        try {
            $saved=[IO.File]::ReadAllText($path) | ConvertFrom-Json
            if ($saved.Version -eq 2 -and $saved.System -ceq $System -and [DateTime]::Parse($saved.Fetched).ToUniversalTime() -gt [DateTime]::UtcNow.AddDays(-7)) { $names=@($saved.Names) }
        } catch { $names=@() }
    }
    if (-not $names.Count) {
        $repository=Get-GloamCoverRepository $System
        $repo=$repository.Name
        $root=Read-GloamCoverTree $repo $repository.Branch
        $directory=@($root.tree | Where-Object { $_.path -ceq 'Named_Boxarts' -and $_.type -eq 'tree' })
        if ($directory.Count -ne 1 -or $directory[0].sha -cnotmatch '^[0-9a-f]{40}$') { throw 'Missing box-art directory.' }
        $tree=Read-GloamCoverTree $repo $directory[0].sha
        # Git symlinks are text pointers on raw/CDN endpoints, not PNG images.
        # Match the real file's TOSEC/title alias instead of downloading the pointer.
        $names=@($tree.tree | Where-Object { $_.type -eq 'blob' -and $_.mode -ne '120000' -and $_.path -cmatch '^[^/\\]+\.png$' } | ForEach-Object { $_.path.Substring(0,$_.path.Length-4) })
        if (-not $names.Count) { throw 'No box-art names in this platform catalog.' }
        [IO.Directory]::CreateDirectory($folder) | Out-Null
        $saved=@{Version=2;System=$System;Fetched=[DateTime]::UtcNow.ToString('o');Names=$names}
        $temporary=$path+'.'+[Guid]::NewGuid().ToString('N')+'.tmp'
        try {
            [IO.File]::WriteAllText($temporary,($saved|ConvertTo-Json -Depth 4),[Text.UTF8Encoding]::new($false))
            if ([IO.File]::Exists($path)) { [IO.File]::Replace($temporary,$path,[NullString]::Value) } else { [IO.File]::Move($temporary,$path) }
        } finally { if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) } }
    }
    $names=@($names | Where-Object { $_ -is [string] -and $_.Length -le 512 -and $_ -notmatch '[/\\\r\n]' } | Sort-Object -Unique)
    $index=New-GloamCoverCatalogIndex $names
    $script:GloamCoverCatalogs[$folder]=$index
    return $index
}
function Get-GloamCoverNameKey([string]$Name) {
    # Dump checks/release numbers are not part of a box title. Keep region,
    # translation and hack markers so a different game is never guessed.
    $name=$Name -replace '^\d{4}\s*-\s*','' -replace '\[!?\]',''
    return (($name.Normalize([Text.NormalizationForm]::FormKC).ToLowerInvariant() -replace '[^\p{L}\p{Nd}]',''))
}
function Get-GloamCoverYear([string]$Name) {
    $year=[regex]::Match($Name,'\(((?:19|20)[0-9]{2})(?:[)\-])')
    if ($year.Success) { return $year.Groups[1].Value }
    return ''
}
function Get-GloamCoverBaseKey([string]$Name) {
    # Regions/revisions share box artwork; hacks, prototypes and demos do not.
    if ($Name -match '[\(\[].*\b(hack|prototype|proto|beta|demo|unl|homebrew)\b') { return '' }
    $title=$Name -replace '^\d{4}\s*-\s*','' -replace '\([^)]*\)|\[[^]]*\]',''
    $title=$title.Trim()
    if ($title -match '^(.*), (The|A|An)$') { $title=$Matches[2]+' '+$Matches[1] }
    return Get-GloamCoverNameKey $title
}
function New-GloamCoverCatalogIndex([string[]]$Names) {
    $exact=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $normalized=@{}; $titles=@{}
    foreach ($name in $Names) {
        [void]$exact.Add($name)
        $key=Get-GloamCoverNameKey $name
        if (-not $normalized.ContainsKey($key)) { $normalized[$key]=[Collections.Generic.List[string]]::new() }
        $normalized[$key].Add($name)
        $title=Get-GloamCoverBaseKey $name
        if ($title) {
            if (-not $titles.ContainsKey($title)) { $titles[$title]=[Collections.Generic.List[string]]::new() }
            $titles[$title].Add($name)
        }
    }
    return [pscustomobject]@{Exact=$exact;Normalized=$normalized;Titles=$titles}
}
function Find-GloamCatalogCoverNames($Catalog, [string]$Name) {
    if ($Catalog.Exact.Contains($Name)) { return $Name }
    $key=Get-GloamCoverNameKey $Name
    if (-not $key) { return }
    $matches=@()
    if ($Catalog.Normalized.ContainsKey($key)) { $matches=@($Catalog.Normalized[$key].ToArray()) }
    if (-not $matches.Count) {
        $base=Get-GloamCoverBaseKey $Name
        if ($base -and $Catalog.Titles.ContainsKey($base)) {
            # These are artwork aliases for the same title, not checksum-based
            # identification. Prefer an English/US box, then a stable name.
            $titles=@($Catalog.Titles[$base].ToArray())
            $year=Get-GloamCoverYear $Name
            $years=@($titles | ForEach-Object { Get-GloamCoverYear $_ } | Where-Object { $_ } | Sort-Object -Unique)
            if ($year -and $years.Count) {
                $titles=@($titles | Where-Object { (Get-GloamCoverYear $_) -ceq $year })
            } elseif (-not $year -and $years.Count -gt 1) {
                $error=[InvalidOperationException]::new('Same-name games from different years require an artwork choice.')
                $error.Data['Choices']=$titles
                throw $error
            }
            $matches=@($titles | Sort-Object @{Expression={if ($_ -match '\(USA') {0} elseif ($_ -match '\(Europe|\(World') {1} else {2}}}, @{Expression={$_}} | Select-Object -First 1)
        }
    }
    if ($matches.Count -eq 1) { return $matches }
    # Ambiguous normalized titles require the chooser, not a first-result guess.
    if ($matches.Count -gt 1) {
        $error=[InvalidOperationException]::new('Multiple artwork title matches. Select the correct title in the artwork chooser.')
        $error.Data['Choices']=$matches
        throw $error
    }
}

function Install-GloamMissingCovers([string]$Root, [string]$Folder, [bool]$Recursive,
    [string]$System, [string]$Region, [bool]$UseDat, [string]$Cache, [string]$WorkDirectory) {
    # Stream one prepared image at a time; large libraries never accumulate
    # thousands of decoded previews in the desktop process.
    Initialize-GloamDat
    $counts=@{Applied=0;Kept=0;Unmatched=0}
    $report=Join-Path $WorkDirectory 'cover-results.jsonl'
    $writer=[IO.StreamWriter]::new($report,$false,[Text.UTF8Encoding]::new($false))
    $candidate=Join-Path $WorkDirectory 'cover-candidate.png'
    try {
        Get-GloamArtworkLibrary $Root $Folder $Recursive 0 | ForEach-Object {
            $row=$_
            Assert-GloamArtworkActive
            if (-not $row.IsFolder) {
                $result=[ordered]@{Content=$row.Content;Result='';Source='';Identification=''}
                try {
                    if ($row.Status -ne 'Missing') { $counts.Kept++; $result.Result='Existing artwork preserved' }
                    else {
                        $match=Get-GloamIdentifiedCover $Root $row.Content $System $row.MatchName $Region $UseDat $Cache
                        [IO.File]::WriteAllBytes($candidate,$match.Bytes)
                        Assert-GloamArtworkActive
                        Set-GloamArtwork $Root $row.Content $candidate (Get-GloamHash $candidate) $match.Url $false
                        $counts.Applied++; $result.Result='Applied'; $result.Source=$match.Url; $result.Identification=$match.Identification
                    }
                } catch {
                    if ($_.Exception -is [OperationCanceledException]) { throw }
                    $counts.Unmatched++; $result.Result=$_.Exception.Message
                }
                $writer.WriteLine(($result|ConvertTo-Json -Compress)); $writer.Flush()
                $done=$counts.Applied+$counts.Kept+$counts.Unmatched
                if ($done%25 -eq 0) { Write-Host ("Covers: $done checked; $($counts.Applied) installed; $($counts.Kept) kept; $($counts.Unmatched) unmatched") }
            }
        }
    } finally {
        $writer.Dispose()
        [IO.File]::WriteAllText((Join-Path $WorkDirectory 'cover-summary.json'), ($counts|ConvertTo-Json), [Text.UTF8Encoding]::new($false))
        if ([IO.File]::Exists($candidate)) { [IO.File]::Delete($candidate) }
        Write-Host ("Covers: $($counts.Applied) installed; $($counts.Kept) kept; $($counts.Unmatched) unmatched. Report: $report")
    }
    return [pscustomobject]$counts
}
