using System;
using System.IO;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using System.Security.Cryptography;
using System.Threading.Tasks;

class Launcher : Form {
    static readonly string Home = Application.StartupPath;
    static readonly string Library = Path.Combine(Home, "ISOs");
    static readonly string Runtime = Path.Combine(Home, "Runtime");

    class Game {
        public string Title, Iso, Id, Hash, Name;
        public Color Accent;
        public Label Status;
        public Button Play;
        public ComboBox Scale;

        public void AddResolution(Panel card) {
            var path=Path.Combine(Home,"Saves",Name,"resolution.txt");
            int scale=Powered ? 5 : 3;
            try {
                int saved;
                if (File.Exists(path) && int.TryParse(File.ReadAllText(path),out saved) && saved>=1 && saved<=(Powered ? 5 : 4))
                    scale=saved;
            } catch (IOException) { }
              catch (UnauthorizedAccessException) { }
            Scale=new ComboBox {
                DropDownStyle=ComboBoxStyle.DropDownList, FlatStyle=FlatStyle.Flat,
                Font=new Font("Segoe UI",15,FontStyle.Regular,GraphicsUnit.Pixel),
                ForeColor=Color.White, BackColor=Color.FromArgb(47,62,85),
                Bounds=new Rectangle(22,164,306,30), AccessibleName=Title+" render resolution"
            };
            for (int i=1;i<=4;i++) Scale.Items.Add(i+"x     "+480*i+" x "+272*i+
                (i==1 ? "     Original" : i==3 ? "     HD" : i==4 ? "     Full HD" : ""));
            if (Powered) Scale.Items.Add("Auto     Up to 3x HD");
            Scale.SelectedIndex=scale-1;
            Scale.SelectionChangeCommitted += delegate {
                try {
                    Directory.CreateDirectory(Path.GetDirectoryName(path));
                    File.WriteAllText(path,(Scale.SelectedIndex+1).ToString());
                } catch (Exception e) {
                    MessageBox.Show("Resolution applies to this session only. "+e.Message,"PoweredMaverick");
                }
            };
            card.Controls.Add(Scale);
        }
        public bool Busy;
        public bool Powered { get { return Name=="PoweredUp"; } }

        public string Resolve(out string disc, out ProcessStartInfo start, bool smoke=false) {
            start=null;
            disc=Path.Combine(Library,Iso);
            string folder=Path.Combine(Runtime,Name);
            string exe=Path.Combine(folder,Name+".exe");
            if (!File.Exists(disc)) return "Missing ISO";
            if (!File.Exists(exe)) return "Missing native runtime";
            string work=Path.Combine(Home,smoke ? "local" : "Saves",Name);
            string args=smoke ? "--check-disc" : "--preview";
            if (Powered) {
                foreach (string file in new [] {"pspdecrypt.exe","avcodec-61.dll","avutil-59.dll","swresample-5.dll"})
                    if (!File.Exists(Path.Combine(folder,file))) return "Incomplete native runtime";
                args=String.Format(
                    "--elf \"{0}\\main.elf\" --evidence \"{0}\\inputs\" --services versions --thread-mode enter "+
                    "--disc \"{1}\" --disc-index \"{0}\\disc-index.tsv\" --args-size 0 --args-address 0 "+
                    "--args-file \"{0}\\empty.bin\" --thread-stack-out stack.bin --uid-seed 276 "+
                    "--me-code \"{0}\\meimg.img\" --me-private-data \"{0}\\meimg.img.2\" "+
                    "--display-timing paced --game-window native --session {2}",
                    PoweredDisc.Cache,disc,smoke ? "window-check" : "live-system-data");
            }
            start=new ProcessStartInfo(exe,args) {
                WorkingDirectory=work, UseShellExecute=false, CreateNoWindow=true,
                RedirectStandardOutput=true, RedirectStandardError=true
            };
            start.EnvironmentVariables[Powered ? "POWEREDUP_RENDER_SCALE" : "MHX_RENDER_SCALE"]=Scale.SelectedIndex==4 ? "auto" : (Scale.SelectedIndex+1).ToString();
            if (Powered) start.EnvironmentVariables["POWEREDUP_WINDOW"]="1";
            return "Ready  /  Native Windows";
        }

        public int Run(ProcessStartInfo start, bool smoke=false) {
            string work=start.WorkingDirectory;
            Directory.CreateDirectory(work);
            if (Powered) Directory.CreateDirectory(Path.Combine(work,"test-profile"));
            string frame=Path.Combine(work,"frame-2410.rgba");
            DateTime previous=File.GetLastWriteTimeUtc(frame);
            using (var guard=new FileStream(Path.Combine(work,"session.lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None))
            using (var log=File.Create(Path.Combine(work,"game.log")))
            using (var err=File.Create(Path.Combine(work,"error.log")))
            using (var process=Process.Start(start)) {
                var output=process.StandardOutput.BaseStream.CopyToAsync(log);
                var errors=process.StandardError.BaseStream.CopyToAsync(err);
                process.WaitForExit();
                Task.WaitAll(output,errors);
                if (smoke && Powered && (File.GetLastWriteTimeUtc(frame)==previous || new FileInfo(frame).Length!=480*272*4))
                    throw new InvalidDataException("Title screen check failed. See "+work);
                return process.ExitCode;
            }
        }

        public void Verify(string disc) {
            using (var stream = File.OpenRead(disc))
            using (var sha = SHA256.Create()) {
                string actual = BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
                if (!actual.Equals(Hash, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Expected an unmodified US " + Id + " disc.\n\n" + disc);
                if (Powered) PoweredDisc.Prepare(stream);
            }
        }
    }

    readonly Game[] games = {
        new Game { Title="Powered Up", Id="ULUS10091", Iso="PoweredUp.iso", Accent=Color.FromArgb(78,219,255),
            Hash="f899de758cdeb733e8e8c81a33cd7d74980862e166d73579284332d17adab06b",
            Name="PoweredUp" },
        new Game { Title="Maverick Hunter X", Id="ULUS10068", Iso="MaverickHunterX.iso", Accent=Color.FromArgb(255,182,89),
            Hash="da9d4b1a4af58a8e7b4fab325dcc95c44df7e2124f9b1edbf4284491bc69db27",
            Name="MaverickHunterX" }
    };

    static Label Caption(Control parent, string text, int x, int y, int size, Color color, bool bold=false) {
        var label = new Label { Text=text, AutoSize=true, Location=new Point(x,y), ForeColor=color,
            Font=new Font("Segoe UI",size,bold ? FontStyle.Bold : FontStyle.Regular,GraphicsUnit.Pixel) };
        parent.Controls.Add(label);
        return label;
    }

    static Button ActionButton(Control parent, string text, int x, int y, int width, Color color) {
        var b = new Button { Text=text, Bounds=new Rectangle(x,y,width,44), BackColor=color,
            ForeColor=Color.FromArgb(13,20,34), Font=new Font("Segoe UI",15,FontStyle.Bold,GraphicsUnit.Pixel),
            FlatStyle=FlatStyle.Flat, Cursor=Cursors.Hand };
        b.FlatAppearance.BorderSize=0;
        parent.Controls.Add(b);
        return b;
    }

    Launcher() {
        Text="PoweredMaverick";
        StartPosition=FormStartPosition.CenterScreen;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        ClientSize=new Size(780,464);
        BackColor=Color.FromArgb(12,18,31);
        var muted=Color.FromArgb(177,193,215);
        Caption(this,Text,26,19,30,Color.White,true);
        ActionButton(this,"Open ISO folder",592,20,158,muted).Click += delegate {
            try { Directory.CreateDirectory(Library); Process.Start("explorer.exe","\"" + Library + "\""); }
            catch(Exception e) { MessageBox.Show(e.Message,Text); }
        };
        int left=30;
        foreach (var g in games) {
            var card=new Panel { Bounds=new Rectangle(left,92,350,308), BackColor=Color.FromArgb(26,37,56) };
            Controls.Add(card);
            card.Controls.Add(new Panel { Dock=DockStyle.Top, Height=4, BackColor=g.Accent });
            Caption(card,"MEGA MAN    /    " + g.Id,20,23,13,g.Accent,true);
            Caption(card,g.Title,18,48,29,Color.White,true);
            Caption(card,@"ISOs\" + g.Iso,20,98,15,muted);
            Caption(card,"RENDER RESOLUTION",20,138,12,muted,true);
            g.AddResolution(card);
            g.Status=Caption(card,"",20,207,15,Color.White);
            g.Play=ActionButton(card,"Play",22,243,306,g.Accent);
            g.Play.Click += delegate { Launch(g); };
            left+=370;
        }
        Caption(this,"Use your own US PSP discs. Open the ISO folder for setup instructions.",28,420,15,muted);
        Activated += delegate { RefreshGames(); };
        RefreshGames();
    }

    void RefreshGames() {
        foreach (var g in games) {
            if (g.Busy) continue;
            ProcessStartInfo start;
            string disc;
            g.Status.Text=g.Resolve(out disc,out start);
            g.Play.Enabled=start!=null;
        }
    }

    async void Launch(Game g) {
        string disc;
        ProcessStartInfo start;
        g.Resolve(out disc,out start);
        if (start==null) { RefreshGames(); return; }
        g.Busy=true;
        g.Play.Enabled=false;
        g.Scale.Enabled=false;
        try {
            g.Status.Text="Checking disc and preparing files...";
            await Task.Run(() => g.Verify(disc));
            g.Status.Text="Running";
            int code=await Task.Run(() => g.Run(start));
            if (code!=0) MessageBox.Show(g.Title+" exited with code "+code+". See "+start.WorkingDirectory,Text);
        } catch(Exception e) { MessageBox.Show(e.Message,Text); }
        finally { g.Scale.Enabled=true; g.Busy=false; RefreshGames(); }
    }

    [STAThread]
    static int Main(string[] args) {
        Application.EnableVisualStyles();
        using (var window=new Launcher()) {
            if (args.Length==1 && (args[0]=="--check" || args[0]=="--smoke")) {
                bool smoke=args[0]=="--smoke";
                int missing=0;
                foreach (var g in window.games) {
                    string disc;
                    ProcessStartInfo start;
                    string status=g.Resolve(out disc,out start,smoke);
                    Console.WriteLine(g.Title+"  "+status+"  "+g.Scale.SelectedItem+"  "+disc);
                    if (start==null) { missing++; continue; }
                    try {
                        g.Verify(disc);
                        if (smoke && g.Run(start,true)!=0) throw new Exception("Native test failed");
                        Console.WriteLine(smoke ? "Native test passed" : "Disc verified");
                    }
                    catch(Exception e) { Console.WriteLine(e.Message); missing++; }
                }
                return missing;
            }
            Application.Run(window);
            return 0;
        }
    }
}
