// The start window, of the arcade version if ARCADE is defined: starts ganbaride.exe and shows what its lobby says (tell() in net.c).
// In the versions that are one single file, ganbaride.exe and all it needs are inside and are put into a folder beside it first
using System; using System.Diagnostics; using System.Drawing; using System.IO; using System.IO.Compression; using System.Reflection; using System.Windows.Forms;
class Start : Form {
#if ARCADE
    const string NAME = "GanbaRide-Arcade", SAVE = "arcade.sav";
#else
    const string NAME = "GanbaRide", SAVE = "ganbaride.sav";
#endif
    static string DIR { get { return Settings.DIR; } } static string T(string zh, string ja) { return Settings.T(zh, ja); }
    Process game; bool playing, stopped, again;
    readonly Label big, small; readonly TextBox pin = null; readonly Button cancel, copy; readonly TableLayoutPanel menu, room;

    static Button Big(string text, Color c, EventHandler click) { var b = new Button {Text = text, Width = 330, Height = 54, FlatStyle = FlatStyle.Flat, BackColor = c, ForeColor = Color.White, Margin = new Padding(6), Font = new Font(Settings.FONT, 13, FontStyle.Bold)}; b.FlatAppearance.BorderSize = 0; b.Click += click; return b; }
    static Label Line(string s) { return new Label {Text = s, AutoSize = true, MaximumSize = new Size(330, 0), Margin = new Padding(8, 0, 6, 10), ForeColor = SystemColors.GrayText}; }
    static TableLayoutPanel Table() { return new TableLayoutPanel {ColumnCount = 1, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = new Padding(10)}; }

    // ---- the files ----
    static bool Prepare() {
        var me = Assembly.GetExecutingAssembly(); var inside = Array.FindAll(me.GetManifestResourceNames(), n => n.EndsWith(".gz")); if (inside.Length == 0) return true;      // made on this computer: everything is beside it already
        string here = DIR, to = Path.Combine(here, NAME + "-data"), mark = Path.Combine(to, "version.txt"), id = me.ManifestModule.ModuleVersionId.ToString();
        try {
            Directory.CreateDirectory(to); foreach (string f in new[] {SAVE, "settings.ini"}) if (File.Exists(Path.Combine(here, f)) && !File.Exists(Path.Combine(to, f))) File.Copy(Path.Combine(here, f), Path.Combine(to, f));      // from a version of several files
            Settings.In(to); if (File.Exists(mark) && File.ReadAllText(mark) == id && Array.TrueForAll(inside, n => File.Exists(Path.Combine(to, n.Substring(0, n.Length - 3))))) return true;
            foreach (string n in inside) using (var from = new GZipStream(me.GetManifestResourceStream(n), CompressionMode.Decompress)) using (var o = File.Create(Path.Combine(to, n.Substring(0, n.Length - 3)))) from.CopyTo(o, 1 << 20);
            File.WriteAllText(mark, id); return true;
        }
        catch (Exception e) { if (!(e is IOException || e is UnauthorizedAccessException)) throw; MessageBox.Show(T("未能在這個資料夾準備遊戲。請先關閉正在執行的遊戲，或者將程式移到另一個資料夾（例如桌面）再試。", "このフォルダーにゲームを用意できません。実行中のゲームを閉じるか、プログラムを別のフォルダー（デスクトップなど）に移してからもう一度お試しください。") + "\n\n" + e.Message, NAME); return false; }
    }
    static bool Ours(string f) { try { using (var s = File.OpenRead(f)) { var b = new byte[16]; return s.Length >= 0x4000000 && s.Read(b, 0, 16) == 16 && b[12] == 'B' && b[13] == '8' && b[14] == 'R' && b[15] == 'J'; } } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; } }
    string rom;
    bool Rom() {                                                       // the player's own game file: in the folder of the program, the one above it, or chosen once and copied
        if (rom != null && File.Exists(rom)) return true;
        foreach (string d in new[] {DIR, Path.Combine(DIR, "..")}) foreach (string f in Directory.GetFiles(d, "*.nds")) if (Ours(f)) { rom = Path.GetFullPath(f); return true; }
        using (var box = new OpenFileDialog {Title = T("請選擇你的遊戲檔案（.nds）", "ゲームファイル（.nds）を選んでください"), Filter = "Nintendo DS (*.nds)|*.nds"}) {
            while (box.ShowDialog(this) == DialogResult.OK) {
                if (!Ours(box.FileName)) { MessageBox.Show(this, T("這不是《Kamen Rider Battle: GanbaRide – Card Battle Taisen》（B8RJ）的遊戲檔案，或者檔案不完整。", "『仮面ライダーバトル ガンバライド カードバトル大戦』（B8RJ）のゲームファイルではないか、ファイルが不完全です。"), Text); continue; }
                string to = Path.Combine(DIR, "game.nds"); Cursor = Cursors.WaitCursor;
                try { File.Copy(box.FileName, to + ".part", true); File.Delete(to); File.Move(to + ".part", to); rom = to; return true; } catch (IOException e) { MessageBox.Show(this, e.Message, Text); } finally { Cursor = Cursors.Default; }
            }
        }
        return false;
    }

    // ---- the game ----
    void Say(string head, string text) { big.Text = head; small.Text = text; }
    void Begin(string arg, string head, string text) {
        if (!Rom()) return;
        playing = stopped = false; copy.Visible = false; Say(head, text); menu.Visible = false; room.Visible = true; cancel.Visible = arg.StartsWith("--host") || arg.StartsWith("--join"); ActiveControl = cancel;
        try { game = Process.Start(new ProcessStartInfo(Path.Combine(DIR, "ganbaride.exe"), arg + " \"" + rom + "\"") {UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardInput = true, WorkingDirectory = DIR}); }
        catch (Exception e) { Menu_(); MessageBox.Show(this, T("未能開始遊戲：", "ゲームを開始できません：") + e.Message, Text); return; }
        var g = game; g.OutputDataReceived += (o, e) => { if (e.Data != null) try { BeginInvoke((Action)(() => Heard(e.Data))); } catch (InvalidOperationException) { } }; g.BeginOutputReadLine();
        g.EnableRaisingEvents = true; g.Exited += (o, e) => { try { BeginInvoke((Action)(() => Ended(g))); } catch (InvalidOperationException) { } };
        if (!cancel.Visible) { playing = true; Hide(); }
    }
    void Heard(string s) {
        var w = s.Split(' ');
        if (w[0] == "pin") { Say(w[1], T("正在準備房間…", "ルームを準備しています…")); copy.Visible = true; }
        else if (w[0] == "wait") small.Text = T("將這個 PIN 告訴朋友，等朋友加入…", "この PIN を友だちに伝えてください。参加を待っています…");
        else if (w[0] == "lan") small.Text = T("連不到互聯網的配對伺服器，現在只能和同一 Wi-Fi 的朋友連線。會繼續嘗試…", "インターネットの接続サーバーにつながりません。今は同じ Wi-Fi の友だちとだけ対戦できます。接続を続けています…");
        else if (w[0] == "search") small.Text = T("正在找這個房間…", "ルームを探しています…");
        else if (w[0] == "none") small.Text = T("還未找到這個房間。請檢查 PIN，並確定朋友的房間仍然開著。會繼續找…", "ルームがまだ見つかりません。PIN と、友だちのルームが開いているかを確認してください。探し続けています…");
        else if (w[0] == "found") small.Text = T("找到朋友了，正在連線…", "友だちが見つかりました。接続しています…");
        else if (w[0] == "slow") small.Text = T("找到朋友了，但目前的連線太慢。會繼續嘗試…", "友だちが見つかりましたが、接続が遅すぎます。接続を続けています…");
        else if (w[0] == "old") small.Text = T("你和朋友的遊戲版本不同，請用同一個版本。", "友だちとゲームのバージョンが違います。同じバージョンを使ってください。");
        else if (w[0] == "play") { playing = true; Hide(); }
    }
    void Ended(Process g) {
        if (g != game) return;
        int code = g.ExitCode; bool was = playing; game = null; Menu_(); Show(); Activate();
        if (code == 3) MessageBox.Show(this, T("朋友離開了，或者連線中斷了。", "友だちが退出したか、接続が切れました。"), Text); else if (!was && !stopped) MessageBox.Show(this, T("未能連線。請再試一次。", "接続できませんでした。もう一度お試しください。"), Text);
    }
    void Menu_() { room.Visible = false; menu.Visible = true; }
    void Stop() { stopped = true; if (game != null && !playing) try { game.Kill(); } catch (Exception) { } }      // only in the lobby, before the game opens its saved game
    void Join() { if (pin.Text.Length == 6) Begin("--join " + pin.Text, pin.Text, T("正在找這個房間…", "ルームを探しています…")); else { MessageBox.Show(this, T("請輸入朋友的 6 位數字 PIN。", "友だちの PIN（数字 6 けた）を入力してください。"), Text); pin.Focus(); } }

    Start() {
        SuspendLayout(); Font = new Font(Settings.FONT, 10); AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi; Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink; menu = Table();
#if ARCADE
        Text = T("GanbaRide 街機版", "GanbaRide アーケード版");
        menu.Controls.Add(Big(T("單人對戰", "ひとりで対戦"), Color.FromArgb(0, 122, 60), delegate { Begin("--solo", "", ""); })); menu.Controls.Add(Line(T("自選第 1 彈至第 9 彈和電腦對手的強度。打贏「困難」之後有 EX 關卡。", "第1弾から第9弾までと、相手の強さを選べます。「むずかしい」に勝つと EX ステージに進みます。")));
        menu.Controls.Add(Big(T("EX BOSS 戰", "EX ボス戦"), Color.FromArgb(178, 24, 43), delegate { Begin("--boss", "", ""); })); menu.Controls.Add(Line(T("選卡之後直接挑戰該彈的 EX BOSS。", "カードを選んだら、その弾の EX ボスにすぐ挑戦します。")));
        menu.Controls.Add(Big(T("開設房間", "ルームを作る"), Color.FromArgb(20, 90, 180), delegate { Begin("--host", "", T("正在開設房間…", "ルームを開いています…")); })); menu.Controls.Add(Line(T("得到一個 PIN，朋友輸入後就可以和你對戰。", "PIN が表示されます。友だちが入力すると対戦できます。")));
        pin = new TextBox {MaxLength = 6, Width = 150, Font = new Font("Consolas", 20), TextAlign = HorizontalAlignment.Center, Margin = new Padding(6, 9, 6, 6), AccessibleName = T("朋友的 PIN", "友だちの PIN"), ImeMode = ImeMode.Disable};
        pin.TextChanged += delegate { string d = ""; foreach (char c in pin.Text) if (c >= '0' && c <= '9') d += c; if (d != pin.Text) { pin.Text = d; pin.SelectionStart = d.Length; } };
        pin.KeyDown += (o, e) => { if (e.KeyCode == Keys.Enter) { e.SuppressKeyPress = true; Join(); } };
        var join = Big(T("加入房間", "参加する"), Color.FromArgb(20, 90, 180), delegate { Join(); }); join.Width = 162;
        var row = new FlowLayoutPanel {AutoSize = true, WrapContents = false, Margin = new Padding(0)}; row.Controls.Add(pin); row.Controls.Add(join); menu.Controls.Add(row); menu.Controls.Add(Line(T("輸入朋友的 6 位數字 PIN。", "友だちの PIN（数字 6 けた）を入力します。")));
        menu.Controls.Add(Big(T("卡片簿", "カードブック"), Color.FromArgb(120, 80, 10), delegate { Begin("--book", "", ""); })); menu.Controls.Add(Line(T("翻看全部卡片，登記我的最愛。選卡時可以直接用我的最愛。", "すべてのカードを見て、おきにいりに登録できます。カード選びでそのまま使えます。")));
#else
        Text = "GanbaRide"; menu.Controls.Add(Big(T("開始遊戲", "ゲームスタート"), Color.FromArgb(0, 122, 60), delegate { Begin("", "", ""); }));
#endif
        var set = new Button {Text = T("設定按鍵、畫面、聲音和語言（言語）…", "キー・画面・音・言語（語言）の設定…"), Width = 330, Height = 40, Margin = new Padding(6)}; set.Click += delegate { if (Settings.Open(this)) { again = true; Close(); } }; menu.Controls.Add(set);
        room = Table(); room.Visible = false;
        big = new Label {AutoSize = true, Font = new Font("Consolas", 48, FontStyle.Bold), Anchor = AnchorStyles.None, Margin = new Padding(6, 24, 6, 12)}; small = new Label {AutoSize = false, Width = 330, Height = 90, TextAlign = ContentAlignment.TopCenter, Margin = new Padding(6), Font = new Font(Settings.FONT, 11)};
        copy = new Button {Text = T("複製 PIN", "PIN をコピー"), AutoSize = true, Padding = new Padding(10, 4, 10, 4), Anchor = AnchorStyles.None}; copy.Click += delegate { try { Clipboard.SetText(big.Text); } catch (System.Runtime.InteropServices.ExternalException) { } };
        cancel = new Button {Text = T("取消", "キャンセル"), AutoSize = true, Padding = new Padding(10, 4, 10, 4), Anchor = AnchorStyles.None, Margin = new Padding(6, 6, 6, 18)}; cancel.Click += delegate { Stop(); };
        foreach (Control c in new Control[] {big, small, copy, cancel}) room.Controls.Add(c);
        Controls.Add(menu); Controls.Add(room); ResumeLayout(true); FormClosing += delegate { Stop(); };
    }
    [STAThread] static void Main() {
        Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false); if (!Prepare()) return; Environment.CurrentDirectory = DIR;
        for (Start f; ;) { Application.Run(f = new Start()); if (!f.again) break; }                // again: in the other language
    }
}
