// The start window of the arcade version: starts ganbaride.exe beside it and shows what its lobby says (tell() in net.c)
using System; using System.Diagnostics; using System.Drawing; using System.IO; using System.Windows.Forms;
class Arcade : Form {
    static readonly string DIR = AppDomain.CurrentDomain.BaseDirectory; Process game; bool playing, host, stopped;
    readonly Label big, small; readonly TextBox pin; readonly Button cancel, copy; readonly TableLayoutPanel menu, room;

    static Button Big(string text, Color c, EventHandler click) { var b = new Button {Text = text, Width = 330, Height = 54, FlatStyle = FlatStyle.Flat, BackColor = c, ForeColor = Color.White, Margin = new Padding(6), Font = new Font("Microsoft JhengHei UI", 13, FontStyle.Bold)}; b.FlatAppearance.BorderSize = 0; b.Click += click; return b; }
    static Label Line(string s) { return new Label {Text = s, AutoSize = true, MaximumSize = new Size(330, 0), Margin = new Padding(8, 0, 6, 10), ForeColor = SystemColors.GrayText}; }
    static TableLayoutPanel Table() { return new TableLayoutPanel {ColumnCount = 1, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = new Padding(10)}; }

    void Say(string head, string text) { big.Text = head; small.Text = text; }
    void Begin(string arg, string head, string text) {
        host = arg == "--host"; playing = stopped = false; copy.Visible = false; Say(head, text); menu.Visible = false; room.Visible = true; cancel.Visible = arg.StartsWith("--host") || arg.StartsWith("--join"); ActiveControl = cancel;
        try { game = Process.Start(new ProcessStartInfo(Path.Combine(DIR, "ganbaride.exe"), arg) {UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardInput = true, WorkingDirectory = DIR}); }
        catch (Exception e) { Menu_(); MessageBox.Show(this, "未能開始遊戲：" + e.Message, Text); return; }
        var g = game; g.OutputDataReceived += (o, e) => { if (e.Data != null) try { BeginInvoke((Action)(() => Heard(e.Data))); } catch (InvalidOperationException) { } }; g.BeginOutputReadLine();
        g.EnableRaisingEvents = true; g.Exited += (o, e) => { try { BeginInvoke((Action)(() => Ended(g))); } catch (InvalidOperationException) { } };
        if (!cancel.Visible) { playing = true; Hide(); }
    }
    void Heard(string s) {
        var w = s.Split(' ');
        if (w[0] == "pin") { Say(w[1], "正在準備房間…"); copy.Visible = true; }
        else if (w[0] == "wait") small.Text = "將這個 PIN 告訴朋友，等朋友加入…";
        else if (w[0] == "lan") small.Text = "連不到互聯網的配對伺服器，現在只能和同一 Wi-Fi 的朋友連線。會繼續嘗試…";
        else if (w[0] == "search") small.Text = "正在找這個房間…";
        else if (w[0] == "none") small.Text = "還未找到這個房間。請檢查 PIN，並確定朋友的房間仍然開著。會繼續找…";
        else if (w[0] == "found") small.Text = "找到朋友了，正在連線…";
        else if (w[0] == "slow") small.Text = "找到朋友了，但目前的連線太慢。會繼續嘗試…";
        else if (w[0] == "old") small.Text = "你和朋友的遊戲版本不同，請用同一個版本。";
        else if (w[0] == "play") { playing = true; Hide(); }
    }
    void Ended(Process g) {
        if (g != game) return;
        int code = g.ExitCode; bool was = playing; game = null; Menu_(); Show(); Activate();
        if (code == 3) MessageBox.Show(this, "朋友離開了，或者連線中斷了。", Text); else if (!was && !stopped) MessageBox.Show(this, "未能連線。請再試一次。", Text);
    }
    void Menu_() { room.Visible = false; menu.Visible = true; }
    void Stop() { stopped = true; if (game != null && !playing) try { game.Kill(); } catch (Exception) { } }      // only in the lobby, before the game opens its saved game
    void Join() { if (pin.Text.Length == 6) Begin("--join " + pin.Text, pin.Text, "正在找這個房間…"); else { MessageBox.Show(this, "請輸入朋友的 6 位數字 PIN。", Text); pin.Focus(); } }

    Arcade() {
        SuspendLayout(); Font = new Font("Microsoft JhengHei UI", 10); AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi; Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        Text = "GanbaRide 街機版"; FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink;
        menu = Table();
        menu.Controls.Add(Big("單人對戰", Color.FromArgb(0, 122, 60), delegate { Begin("--solo", "", ""); })); menu.Controls.Add(Line("自選第 1 彈至第 9 彈和電腦對手的強度。打贏「困難」之後有 EX 關卡。"));
        menu.Controls.Add(Big("EX BOSS 戰", Color.FromArgb(178, 24, 43), delegate { Begin("--boss", "", ""); })); menu.Controls.Add(Line("選卡之後直接挑戰該彈的 EX BOSS。"));
        menu.Controls.Add(Big("開設房間", Color.FromArgb(20, 90, 180), delegate { Begin("--host", "", "正在開設房間…"); })); menu.Controls.Add(Line("得到一個 PIN，朋友輸入後就可以和你對戰。"));
        pin = new TextBox {MaxLength = 6, Width = 150, Font = new Font("Consolas", 20), TextAlign = HorizontalAlignment.Center, Margin = new Padding(6, 9, 6, 6), AccessibleName = "朋友的 PIN", ImeMode = ImeMode.Disable};
        pin.TextChanged += delegate { string d = ""; foreach (char c in pin.Text) if (c >= '0' && c <= '9') d += c; if (d != pin.Text) { pin.Text = d; pin.SelectionStart = d.Length; } };
        pin.KeyDown += (o, e) => { if (e.KeyCode == Keys.Enter) { e.SuppressKeyPress = true; Join(); } };
        var join = Big("加入房間", Color.FromArgb(20, 90, 180), delegate { Join(); }); join.Width = 162;
        var row = new FlowLayoutPanel {AutoSize = true, WrapContents = false, Margin = new Padding(0)}; row.Controls.Add(pin); row.Controls.Add(join); menu.Controls.Add(row); menu.Controls.Add(Line("輸入朋友的 6 位數字 PIN。"));
        menu.Controls.Add(Big("卡片簿", Color.FromArgb(120, 80, 10), delegate { Begin("--book", "", ""); })); menu.Controls.Add(Line("翻看全部卡片，登記我的最愛。選卡時可以直接用我的最愛。"));
        var set = new Button {Text = "設定按鍵、畫面和聲音…", AutoSize = true, Padding = new Padding(10, 4, 10, 4), Margin = new Padding(6)}; set.Click += delegate { try { Process.Start(Path.Combine(DIR, "settings.exe")); } catch (Exception e) { MessageBox.Show(this, e.Message, Text); } }; menu.Controls.Add(set);
        room = Table(); room.Visible = false;
        big = new Label {AutoSize = true, Font = new Font("Consolas", 48, FontStyle.Bold), Anchor = AnchorStyles.None, Margin = new Padding(6, 24, 6, 12)}; small = new Label {AutoSize = false, Width = 330, Height = 90, TextAlign = ContentAlignment.TopCenter, Margin = new Padding(6), Font = new Font("Microsoft JhengHei UI", 11)};
        copy = new Button {Text = "複製 PIN", AutoSize = true, Padding = new Padding(10, 4, 10, 4), Anchor = AnchorStyles.None}; copy.Click += delegate { try { Clipboard.SetText(big.Text); } catch (System.Runtime.InteropServices.ExternalException) { } };
        cancel = new Button {Text = "取消", AutoSize = true, Padding = new Padding(10, 4, 10, 4), Anchor = AnchorStyles.None, Margin = new Padding(6, 6, 6, 18)}; cancel.Click += delegate { Stop(); };
        foreach (Control c in new Control[] {big, small, copy, cancel}) room.Controls.Add(c);
        Controls.Add(menu); Controls.Add(room); ResumeLayout(true); FormClosing += delegate { Stop(); };
    }
    [STAThread] static void Main() { Environment.CurrentDirectory = DIR; Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false); Application.Run(new Arcade()); }
}
