using System;
using System.IO;
using System.Diagnostics;
using System.IO.Compression;
using System.Collections.Generic;
using System.Reflection;
using System.Security.Cryptography;

// All offsets below describe the SHA-256 verified US ULUS10091 image only.
static class PoweredDisc {
    public static readonly string Cache = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Cache","ULUS10091");
    static readonly string Tool = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Runtime","PoweredUp","pspdecrypt.exe");

    static byte[] Resource(string name) {
        using (var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
        using (var data=new MemoryStream()) {
            stream.CopyTo(data);
            return data.ToArray();
        }
    }

    static readonly string[] Manifest = System.Text.Encoding.ASCII.GetString(Resource("inputs.txt"))
        .Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);

    static bool Valid(string dir) {
        using (var sha=SHA256.Create()) {
            foreach (string row in Manifest) {
                var fields=row.Split(' ');
                var file=new FileInfo(Path.Combine(dir,fields[0]));
                if (!file.Exists || file.Length!=int.Parse(fields[2])) return false;
                using (var stream=file.OpenRead()) {
                    if (!String.Equals(BitConverter.ToString(sha.ComputeHash(stream)).Replace("-",""),
                        fields[3],StringComparison.OrdinalIgnoreCase)) return false;
                }
            }
        }
        return true;
    }

    public static void Prepare(Stream iso) {
        var parent=Directory.CreateDirectory(Path.GetDirectoryName(Cache));
        using (var guard=new FileStream(Path.Combine(parent.FullName,"import.lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)) {
            if (Valid(Cache)) return;
            string temp=Directory.CreateDirectory(Path.Combine(parent.FullName,Guid.NewGuid().ToString("N"))).FullName;
            try {
                string stage=Directory.CreateDirectory(Path.Combine(temp,"result")).FullName;
                Extract(iso,temp,stage);
                if (!Valid(stage)) throw new InvalidDataException("Powered Up import verification failed.");
                // Preserve an existing damaged cache. Never touch the disc or saves.
                if (Directory.Exists(Cache)) Directory.Move(Cache,Cache+".old-"+Guid.NewGuid().ToString("N"));
                Directory.Move(stage,Cache);
            } finally { Directory.Delete(temp,true); }
        }
    }

    static void Unpack(string temp,byte[] bytes,bool firmware=false) {
        File.WriteAllBytes(Path.Combine(temp,"source.prx"),bytes);
        string args=firmware ? "--outdir update source.prx" : "-o module.bin source.prx";
        using (var proc=Process.Start(new ProcessStartInfo(Tool,args) {
            WorkingDirectory=temp,UseShellExecute=false,CreateNoWindow=true
        })) {
            proc.WaitForExit();
            if (proc.ExitCode!=0) throw new InvalidDataException("Could not unpack the disc. Check pspdecrypt.exe.");
        }
    }

    static byte[] Decode(string temp,byte[] raw,bool main) {
        // Disc PRXs wrap the executable in a 64-byte SCE header.
        byte[] source=new byte[raw.Length-(main?0:64)];
        Buffer.BlockCopy(raw,raw.Length-source.Length,source,0,source.Length);
        Unpack(temp,source);
        string path=Path.Combine(temp,"module.bin");
        byte[] decoded=File.ReadAllBytes(path);
        File.Delete(path);
        if (main) {
            // The profile hashes the full in-place buffer, including the final
            // aligned padding and the untouched tail of the original container.
            Buffer.BlockCopy(decoded,0,source,0,decoded.Length);
            for (int i=0;i<8;i++) source[decoded.Length+i]=(byte)(255-17*i);
            return source;
        }
        using (var gzip=new GZipStream(new MemoryStream(decoded),CompressionMode.Decompress))
        using (var data=new MemoryStream()) {
            gzip.CopyTo(data);
            return data.ToArray();
        }
    }

    static void Extract(Stream iso,string temp,string stage) {
        string inputs=Directory.CreateDirectory(Path.Combine(stage,"inputs")).FullName;
        var index=Resource("disc-index.tsv");
        File.WriteAllBytes(Path.Combine(stage,"disc-index.tsv"),index);
        File.WriteAllBytes(Path.Combine(stage,"empty.bin"),new byte[0]);
        string[] modules={"audiocodec","libatrac3plus","libfont","mpeg","mpegbase","psmf","sc_sascore","videocodec"};
        string[] names={"codec","atrac","font","mpeg","mpegbase","psmf","sas","video"};
        int[] bases={0x9ac4000,0x9ac8000,0x9aee000,0x9ae3000,0x9ae0000,0x9aeb000,0x9ac0000,0x9acc000};
        foreach (string row in System.Text.Encoding.ASCII.GetString(index).Split('\n')) {
            var fields=row.Split('\t');
            string path=fields[0];
            bool main=path=="/PSP_GAME/SYSDIR/EBOOT.BIN";
            bool update=path=="/PSP_GAME/SYSDIR/UPDATE/DATA.BIN";
            if (!main && !update && !path.EndsWith(".prx")) continue;
            iso.Position=int.Parse(fields[1]);
            byte[] raw=new BinaryReader(iso).ReadBytes(int.Parse(fields[2]));
            if (update) {
                Unpack(temp,raw,true);
                foreach (string name in new[]{"meimg.img","meimg.img.2"})
                    File.Copy(Path.Combine(temp,"update/F0/kd/resource",name),Path.Combine(stage,name));
                continue;
            }
            byte[] elf=Decode(temp,raw,main);
            if (main) {
                File.WriteAllBytes(Path.Combine(stage,"main.elf"),elf);
                byte[] image=Relocate(elf,0x8804000);
                foreach (string spec in Manifest) {
                    var item=spec.Split(' ');
                    int offset=int.Parse(item[1]);
                    if (offset<0) continue;
                    using (var file=File.Create(Path.Combine(stage,item[0])))
                        file.Write(image,offset,int.Parse(item[2]));
                }
            } else {
                int i=Array.IndexOf(modules,Path.GetFileNameWithoutExtension(path));
                string prefix=Path.Combine(inputs,names[i]);
                File.WriteAllBytes(prefix+".encrypted.bin",raw);
                File.WriteAllBytes(prefix+".elf",elf);
                File.WriteAllBytes(prefix+".image.bin",Relocate(elf,bases[i]));
            }
        }
    }

    static int Word(byte[] b,int at) { return BitConverter.ToInt32(b,at); }
    static void Put(byte[] b,int at,int word,int count=4) {
        Buffer.BlockCopy(BitConverter.GetBytes(word),0,b,at,count);
    }

    // PSP SHT_PSPREL records specify both the target and the base segment.
    static byte[] Relocate(byte[] elf,int load) {
        int[] segments={Word(elf,60),Word(elf,92)};
        int size=0;
        for (int i=0;i<2;i++) {
            int length=Word(elf,72+32*i);
            if (length>0) size=Math.Max(size,segments[i]+length);
        }
        var image=new byte[size];
        for (int i=0;i<2;i++) {
            int len=Word(elf,68+32*i);
            if (len>0) Buffer.BlockCopy(elf,Word(elf,56+32*i),image,segments[i],len);
        }
        var pending=new List<Tuple<int,int>>();
        int section=Word(elf,32);
        for (int i=0;i<BitConverter.ToUInt16(elf,48);i++,section+=40) {
            if (Word(elf,section+4)!=0x700000a0) continue;
            int start=Word(elf,section+16),end=start+Word(elf,section+20);
            for (int p=start;p<end;p+=8) {
                int at=segments[elf[p+5]]+Word(elf,p);
                int add=load+segments[BitConverter.ToUInt16(elf,p+6)];
                int w=Word(image,at);
                switch (elf[p+4]) {
                    case 2: Put(image,at,unchecked(w+add)); break;
                    case 4: Put(image,at,(w & ~0x3ffffff)|((w+(add>>2))&0x3ffffff)); break;
                    case 5: pending.Add(Tuple.Create(at,add)); break;
                    case 6:
                        int lo=(short)w;
                        foreach (var hi in pending)
                            Put(image,hi.Item1,Word(image,hi.Item1)+((lo+hi.Item2+32768)>>16),2);
                        pending.Clear();
                        Put(image,at,lo+add,2);
                        break;
                    default: throw new InvalidDataException("Unknown PSP relocation.");
                }
            }
            if (pending.Count!=0) throw new InvalidDataException("Unpaired PSP relocation.");
        }
        return image;
    }
}
