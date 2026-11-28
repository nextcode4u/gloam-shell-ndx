// SPDX-License-Identifier: GPL-3.0-or-later
// Bounded metadata parsing and streaming ROM fingerprints for desktop setup.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Xml;

public sealed class GloamDatEntry
{
    public string Name, RomName, Sha1, Md5, Crc;
    public long Size;
}
public sealed class GloamFingerprint
{
    public string Sha1, Md5, Crc;
    public string Description = "Complete file";
    public long Size;
}
// Each record is indexed by its strongest available digest. A bad strong hash
// therefore cannot accidentally match through a weaker digest in the same row.
public sealed class GloamDatIndex
{
    readonly Dictionary<string, List<GloamDatEntry>> entries =
        new Dictionary<string, List<GloamDatEntry>>(StringComparer.Ordinal);

    static string Key(long size, string kind, string digest)
    {
        return size.ToString(CultureInfo.InvariantCulture) + ":" + kind + ":" + digest;
    }

    public GloamDatIndex(GloamDatEntry[] records)
    {
        foreach (var entry in records) {
            string kind = entry.Sha1.Length != 0 ? "sha1" : entry.Md5.Length != 0 ? "md5" : "crc";
            string digest = kind == "sha1" ? entry.Sha1 : kind == "md5" ? entry.Md5 : entry.Crc;
            string key = Key(entry.Size, kind, digest);
            List<GloamDatEntry> matches;
            if (!entries.TryGetValue(key, out matches)) entries[key] = matches = new List<GloamDatEntry>();
            matches.Add(entry);
        }
    }

    public GloamDatEntry[] Find(GloamFingerprint fingerprint)
    {
        var result = new List<GloamDatEntry>();
        string[] kinds = { "sha1", "md5", "crc" };
        string[] digests = { fingerprint.Sha1, fingerprint.Md5, fingerprint.Crc };
        for (int i = 0; i < kinds.Length; i++) {
            List<GloamDatEntry> matches;
            if (entries.TryGetValue(Key(fingerprint.Size, kinds[i], digests[i]), out matches))
                result.AddRange(matches);
        }
        return result.ToArray();
    }
}
public static class GloamDat
{
    static string Hex(byte[] bytes) { return BitConverter.ToString(bytes).Replace("-", "").ToLowerInvariant(); }
    public static GloamFingerprint Fingerprint(string path)
    {
        using (var file = File.OpenRead(path)) return FingerprintStream(file, file.Length);
    }
    static GloamFingerprint FingerprintStream(Stream file, long size)
    {
        using (var sha = SHA1.Create())
        using (var md5 = MD5.Create()) {
            if (size > 1024L * 1024 * 1024) throw new InvalidDataException("Identification limit is 1 GiB per file.");
            var table = new uint[256];
            for (uint i = 0; i < 256; i++) {
                uint c = i;
                for (int j = 0; j < 8; j++) c = (c & 1) != 0 ? 0xedb88320U ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
            uint crc = 0xffffffffU;
            var buffer = new byte[65536];
            int read; long total = 0;
            while ((read = file.Read(buffer, 0, buffer.Length)) != 0) {
                total += read;
                if (total > size) throw new IOException("Content changed during identification.");
                sha.TransformBlock(buffer, 0, read, buffer, 0);
                md5.TransformBlock(buffer, 0, read, buffer, 0);
                for (int i = 0; i < read; i++) crc = table[(crc ^ buffer[i]) & 255] ^ (crc >> 8);
            }
            if (total != size) throw new IOException("Content changed during identification.");
            sha.TransformFinalBlock(new byte[0], 0, 0); md5.TransformFinalBlock(new byte[0], 0, 0);
            return new GloamFingerprint { Size=size, Sha1=Hex(sha.Hash), Md5=Hex(md5.Hash), Crc=(crc ^ 0xffffffffU).ToString("x8") };
        }
    }
    static GloamFingerprint[] FingerprintVariants(Func<Stream> open, long length, string name, string label)
    {
        var result = new List<GloamFingerprint>();
        using (var stream = open()) {
            var whole = FingerprintStream(stream, length);
            whole.Description = label;
            result.Add(whole);
        }
        string extension = Path.GetExtension(name).ToLowerInvariant();
        int skip = 0;
        string reason = "";
        if (extension == ".nes" && length > 16) {
            using (var stream = open()) {
                var header = new byte[16];
                int count = 0, read;
                while (count < header.Length && (read = stream.Read(header, count, header.Length-count)) > 0) count += read;
                if (count == 16 && header[0] == 78 && header[1] == 69 && header[2] == 83 && header[3] == 26) {
                    skip = (header[6] & 4) != 0 ? 528 : 16;
                    reason = "iNES header/trainer excluded";
                }
            }
        } else if ((extension == ".smc" || extension == ".sfc") && length > 512 && length % 1024 == 512) {
            skip = 512;
            reason = "possible SNES copier header excluded";
        }
        if (skip > 0 && length > skip) {
            using (var stream = open()) {
                for (int i = 0; i < skip; i++) if (stream.ReadByte() < 0) throw new EndOfStreamException();
                var payload = FingerprintStream(stream, length-skip);
                payload.Description = label + "; " + reason;
                result.Add(payload);
            }
        }
        return result.ToArray();
    }
    const string RomExtensions = "|.nds|.dsi|.srl|.nes|.sfc|.smc|.gb|.gbc|.gba|.gen|.md|.sms|.gg|.sg|.pce|.ws|.wsc|.ngp|.ngc|.a26|.a52|.a78|.lnx|.col|.rom|.bin|.dsk|.tap|.tzx|.z80|.int|.min|";
    static bool RomMember(ZipArchiveEntry entry) {
        string extension = Path.GetExtension(entry.Name).ToLowerInvariant();
        return extension.Length > 0 && RomExtensions.Contains("|" + extension + "|");
    }
    public static string[] ArchiveMembers(string path) {
        if (new FileInfo(path).Length > 1024L*1024*1024) throw new InvalidDataException("ZIP exceeds 1 GiB.");
        using (var file = File.OpenRead(path))
        using (var archive = new ZipArchive(file, ZipArchiveMode.Read)) {
            if (archive.Entries.Count > 256) throw new InvalidDataException("ZIP exceeds 256 members.");
            var names = new List<string>();
            foreach (var entry in archive.Entries) if (RomMember(entry)) names.Add(entry.FullName);
            return names.ToArray();
        }
    }
    public static GloamFingerprint[] Identify(string path) { return Identify(path, ""); }
    public static GloamFingerprint[] Identify(string path, string selectedMember)
    {
        if (!String.Equals(Path.GetExtension(path), ".zip", StringComparison.OrdinalIgnoreCase))
            return FingerprintVariants(() => File.OpenRead(path), new FileInfo(path).Length, path, "Complete file");
        if (new FileInfo(path).Length > 1024L*1024*1024) throw new InvalidDataException("ZIP exceeds 1 GiB.");
        using (var file = File.OpenRead(path))
        using (var archive = new ZipArchive(file, ZipArchiveMode.Read)) {
            if (archive.Entries.Count > 256) throw new InvalidDataException("ZIP exceeds 256 members.");
            ZipArchiveEntry member = null;
            foreach (var entry in archive.Entries) {
                if (!RomMember(entry) || (!String.IsNullOrEmpty(selectedMember) && entry.FullName != selectedMember)) continue;
                if (member != null) throw new InvalidDataException("ZIP contains multiple ROM candidates; select a unique member for identification.");
                member = entry;
            }
            if (member == null) throw new InvalidDataException("ZIP contains no supported ROM member.");
            if (member.Length > 1024L*1024*1024 || member.Length > Math.Max(1L, member.CompressedLength)*1000)
                throw new InvalidDataException("ZIP member exceeds identification size/ratio limits.");
            // Read only: member names are never used as extraction paths.
            return FingerprintVariants(() => member.Open(), member.Length, member.Name, "ZIP member: " + member.FullName);
        }
    }
    static string Value(Dictionary<string,string> fields, string key)
    {
        string result; return fields.TryGetValue(key, out result) ? result : "";
    }
    static void Add(List<GloamDatEntry> output, string title, Dictionary<string,string> rom)
    {
        long size;
        if (String.IsNullOrWhiteSpace(title) || title.Length > 1024 || !Int64.TryParse(Value(rom,"size"), NumberStyles.None, CultureInfo.InvariantCulture, out size) || size < 0) return;
        string sha=Value(rom,"sha1"), md5=Value(rom,"md5"), crc=Value(rom,"crc");
        if (sha.Length > 0 && !Regex.IsMatch(sha,"\\A[0-9a-fA-F]{40}\\z")) return;
        if (md5.Length > 0 && !Regex.IsMatch(md5,"\\A[0-9a-fA-F]{32}\\z")) return;
        if (crc.Length > 0 && !Regex.IsMatch(crc,"\\A[0-9a-fA-F]{8}\\z")) return;
        if (sha.Length == 0 && md5.Length == 0 && crc.Length == 0) return;
        if (output.Count >= 250000) throw new InvalidDataException("DAT exceeds 250,000 entries; select a smaller DAT.");
        output.Add(new GloamDatEntry { Name=title, RomName=Value(rom,"name"), Size=size, Sha1=sha.ToLowerInvariant(), Md5=md5.ToLowerInvariant(), Crc=crc.ToLowerInvariant() });
    }
    public static string Match(GloamDatEntry entry, GloamFingerprint file)
    {
        if (entry.Size != file.Size) return "";
        // A stronger recorded digest must match; never fall back to CRC after
        // a SHA-1/MD5 mismatch in the same record.
        if (entry.Sha1.Length != 0) return entry.Sha1 == file.Sha1 ? "SHA-1 + size" : "";
        if (entry.Md5.Length != 0) return entry.Md5 == file.Md5 ? "MD5 + size" : "";
        return entry.Crc == file.Crc ? "CRC32 + size (weaker)" : "";
    }
    sealed class Node {
        public string Type;
        public Dictionary<string,string> Fields = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        public List<Node> Children = new List<Node>();
    }
    sealed class Lexer {
        readonly string text; int offset; int tokens;
        public Lexer(string value) { text=value; }
        public string Next() {
            while (offset < text.Length && Char.IsWhiteSpace(text[offset])) offset++;
            if (offset == text.Length) return null;
            if (++tokens > 4000000) throw new InvalidDataException("DAT token limit exceeded.");
            char c=text[offset++];
            if (c == '(' || c == ')') return c.ToString();
            if (c == '"') {
                var value=new StringBuilder();
                while (offset < text.Length) {
                    c=text[offset++];
                    if (c == '"') return value.ToString();
                    if (c == '\\' && offset < text.Length && (text[offset] == '\\' || text[offset] == '"')) c=text[offset++];
                    value.Append(c);
                }
                throw new InvalidDataException("Unterminated DAT string.");
            }
            int start=offset-1;
            while (offset < text.Length && !Char.IsWhiteSpace(text[offset]) && text[offset] != '(' && text[offset] != ')') offset++;
            return text.Substring(start,offset-start);
        }
    }
    static Node Block(Lexer lexer, string type, int depth) {
        if (depth > 8) throw new InvalidDataException("DAT nesting limit exceeded.");
        var node=new Node {Type=type};
        string key;
        while ((key=lexer.Next()) != ")") {
            if (key == null || key == "(") throw new InvalidDataException("Malformed DAT block.");
            string value=lexer.Next();
            if (value == null || value == ")") throw new InvalidDataException("Missing DAT value.");
            if (value == "(") node.Children.Add(Block(lexer,key,depth+1));
            else node.Fields[key]=value;
        }
        return node;
    }
    public static GloamDatEntry[] Read(string path)
    {
        if (new FileInfo(path).Length > 32 * 1024 * 1024) throw new InvalidDataException("DAT exceeds 32 MiB; select a system-specific file.");
        string text=File.ReadAllText(path).TrimStart('\ufeff',' ','\t','\r','\n');
        var output=new List<GloamDatEntry>();
        if (text.StartsWith("<", StringComparison.Ordinal)) {
            var settings=new XmlReaderSettings { DtdProcessing=DtdProcessing.Ignore, XmlResolver=null, MaxCharactersInDocument=32*1024*1024, MaxCharactersFromEntities=1024 };
            using (var reader=XmlReader.Create(new StringReader(text), settings)) {
                string title="";
                while (reader.Read()) {
                    if (reader.NodeType == XmlNodeType.Element && (reader.Name == "game" || reader.Name == "machine")) title=reader.GetAttribute("name") ?? "";
                    if (reader.NodeType == XmlNodeType.EndElement && (reader.Name == "game" || reader.Name == "machine")) title="";
                    if (reader.NodeType != XmlNodeType.Element || reader.Name != "rom") continue;
                    var fields=new Dictionary<string,string>();
                    foreach (string key in new [] {"name","size","sha1","md5","crc"}) fields[key]=reader.GetAttribute(key) ?? "";
                    Add(output,title,fields);
                }
            }
        } else {
            var lexer=new Lexer(text); string type;
            while ((type=lexer.Next()) != null) {
                if (lexer.Next() != "(") throw new InvalidDataException("Expected a clrmamepro DAT block.");
                var node=Block(lexer,type,0);
                if (type != "game" && type != "machine") continue;
                foreach (var child in node.Children) if (child.Type == "rom") Add(output,Value(node.Fields,"name"),child.Fields);
            }
        }
        if (output.Count == 0) throw new InvalidDataException("No ROM size/hash records found in this DAT.");
        return output.ToArray();
    }
}

// Native ancestor checks avoid PowerShell's per-exception/provider overhead on
// large cover batches. Every call still checks for newly introduced junctions.
public static class GloamSafePaths
{
    public static string Resolve(string root, string relative)
    {
        if (String.IsNullOrEmpty(root) || !Directory.Exists(root))
            throw new IOException("Choose an existing SD card or staging folder first.");
        if (String.IsNullOrEmpty(relative) || relative[0] == '/' || relative[0] == '\\')
            throw new ArgumentException("Invalid SD-relative path.");
        foreach (char character in relative)
            if (character == ':' || character < 32)
                throw new ArgumentException("Invalid SD-relative path.");
        foreach (string part in relative.Split(new char[] { '/', '\\' }, StringSplitOptions.RemoveEmptyEntries))
            if (part == "." || part == "..")
                throw new ArgumentException("Invalid SD-relative path.");
        string normalizedRoot = Path.GetFullPath(root).TrimEnd('\\') + "\\";
        string system = Environment.GetEnvironmentVariable("SystemDrive");
        if (!String.IsNullOrEmpty(system) && String.Equals(normalizedRoot.TrimEnd('\\'), system, StringComparison.OrdinalIgnoreCase))
            throw new ArgumentException("Choose the SD card or a staging folder, not the Windows system drive.");
        string path = Path.GetFullPath(Path.Combine(normalizedRoot, relative));
        if (!path.StartsWith(normalizedRoot, StringComparison.OrdinalIgnoreCase))
            throw new ArgumentException("Path leaves the selected SD folder.");
        for (string cursor = path; !String.IsNullOrEmpty(cursor); cursor = Path.GetDirectoryName(cursor)) {
            FileAttributes attributes;
            try { attributes = File.GetAttributes(cursor); }
            catch (FileNotFoundException) { continue; }
            catch (DirectoryNotFoundException) { continue; }
            if ((attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Linked SD paths are not supported.");
            if (!String.Equals(cursor, path, StringComparison.OrdinalIgnoreCase) && (attributes & FileAttributes.Directory) == 0)
                throw new IOException("A parent path is a file.");
        }
        return path;
    }
}
