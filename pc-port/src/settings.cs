// The settings, a program of its own and a window of start.cs. Writes settings.ini, which the game reads (settings() in main.c has the same names and defaults)
using System; using System.Diagnostics; using System.Drawing; using System.IO; using System.Runtime.InteropServices; using System.Text; using System.Windows.Forms;
class Settings : Form {
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool WritePrivateProfileStringW(string part, string name, string value, string file);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern int GetPrivateProfileIntW(string part, string name, int def, string file);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetKeyNameTextW(int place, StringBuilder s, int max);
    const string SDL = "SDL3.dll"; const CallingConvention C = CallingConvention.Cdecl;
    [DllImport(SDL, CallingConvention = C)] static extern void SDL_SetMainReady();
    [DllImport(SDL, CallingConvention = C)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_Init(uint what);
    [DllImport(SDL, CallingConvention = C)] static extern void SDL_QuitSubSystem(uint what);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr LoadLibraryW(string file);
    [DllImport(SDL, CallingConvention = C)] static extern void SDL_PumpEvents();
    [DllImport(SDL, CallingConvention = C)] static extern IntPtr SDL_GetGamepads(out int n);
    [DllImport(SDL, CallingConvention = C)] static extern void SDL_free(IntPtr p);
    [DllImport(SDL, CallingConvention = C)] static extern IntPtr SDL_OpenGamepad(uint id);
    [DllImport(SDL, CallingConvention = C)] static extern void SDL_CloseGamepad(IntPtr pad);
    [DllImport(SDL, CallingConvention = C)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_GamepadConnected(IntPtr pad);
    [DllImport(SDL, CallingConvention = C)] static extern IntPtr SDL_GetGamepadName(IntPtr pad);
    [DllImport(SDL, CallingConvention = C)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_GetGamepadButton(IntPtr pad, int button);
    [DllImport(SDL, CallingConvention = C)] static extern short SDL_GetGamepadAxis(IntPtr pad, int axis);

    // every text of the window is there twice: Traditional Chinese, and Japanese if that is the language of the game
    public static string DIR = AppDomain.CurrentDomain.BaseDirectory; static string FILE = Path.Combine(DIR, "settings.ini");
    public static void In(string dir) { DIR = dir + "\\"; FILE = Path.Combine(DIR, "settings.ini"); }
    public static bool Ja { get { return Read("game", "japanese", 0, 1) == 1; } }
    public static string T(string zh, string ja) { return Ja ? ja : zh; }
    public static string FONT { get { return Ja ? "Yu Gothic UI" : "Microsoft JhengHei UI"; } }
    public static bool Open(IWin32Window owner) { bool was = Ja; for (bool more = true; more;) using (var s = new Settings(true)) { s.ShowDialog(owner); more = s.again; } return Ja != was; }      // true: the language has changed

    // in the order of the window; name in the file, text, default key, default controller button (numbers of SDL, 100 and 101 = triggers)
    readonly object[][] ROWS = {
        new object[] {"y", T("綠色鍵（Y）", "緑ボタン（Y）"), 0x1e, 2, Color.LimeGreen}, new object[] {"a", T("藍色鍵／確定（A）", "青ボタン／決定（A）"), 0x20, 1, Color.DodgerBlue}, new object[] {"x", T("紅色鍵（X）", "赤ボタン（X）"), 0x11, 3, Color.Crimson}, new object[] {"b", T("腰帶／返回（B）", "ベルト／もどる（B）"), 0x1f, 0, Color.MediumPurple},
        new object[] {"l", "L", 0x10, 9, null}, new object[] {"r", "R", 0x12, 10, null}, new object[] {"start", "START", 0x1c, 6, null}, new object[] {"select", "SELECT", 0x36, 4, null},
        new object[] {"up", "上", 0x148, 11, null}, new object[] {"down", "下", 0x150, 12, null}, new object[] {"left", "左", 0x14b, 13, null}, new object[] {"right", "右", 0x14d, 14, null},
        new object[] {"speed", T("加速（2×、4×、正常）", "早送り（2×・4×・ふつう）"), 0x21, 101, null}};
    static readonly string[] BUTTONS = {"A／✕", "B／○", "X／□", "Y／△", "View／Share", "Guide", "Menu／Options", "LS", "RS", "LB／L1", "RB／R1", "十字 ↑", "十字 ↓", "十字 ←", "十字 →"};
    readonly Button[,] box = new Button[13, 2]; readonly int[,] now = new int[13, 2];
    readonly ComboBox layout, size, language; readonly CheckBox smooth, cards; readonly TrackBar volume; readonly Label percent, padName; readonly Timer timer = new Timer {Interval = 15};
    int row = -1, column; IntPtr pad; bool sdl, filling, again; int[] before = new int[0];        // row, column: the box that waits for a key; before: the buttons held when it began to wait

    static int Read(string part, string name, int def, int max) { int v = GetPrivateProfileIntW(part, name, def, FILE); return v < 0 || v > max ? def : v; }
    bool Write(string part, string name, int value) {
        if (WritePrivateProfileStringW(part, name, value.ToString(), FILE)) return true;
        MessageBox.Show(this, T("未能儲存設定：", "設定を保存できません：") + "\n" + FILE + "\n" + new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error()).Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error); return false;
    }
    static string Called(int col, int v) {
        if (col == 1) return v == 100 ? "LT／L2" : v == 101 ? "RT／R2" : v < BUTTONS.Length ? BUTTONS[v] : T("按鈕 ", "ボタン ") + v;
        if (v == 0) return T("（無）", "（なし）");
        var s = new StringBuilder(64); return GetKeyNameTextW((v & 255) << 16 | (v >> 8) << 24, s, 64) > 0 ? s.ToString() : T("鍵 ", "キー ") + v;
    }
    void Put(int r, int col, int v) {                                  // a key belongs to one row: the row that had it gets this row's old one
        for (int i = 0; i < ROWS.Length; i++) if (i != r && now[i, col] == v) { now[i, col] = now[r, col]; if (!Write(Part(col), (string)ROWS[i][0], now[i, col])) return; }
        now[r, col] = v; Write(Part(col), (string)ROWS[r][0], v);
    }
    static string Part(int col) { return col == 0 ? "keys" : "pad"; }
    void Wait(int r, int col) { row = r; column = col; before = Held().ToArray(); Show_(); if (r >= 0) box[r, col].Focus(); }
    void Show_() { for (int i = 0; i < ROWS.Length; i++) for (int c = 0; c < 2; c++) { bool w = i == row && c == column; box[i, c].Text = w ? (c == 0 ? T("請按鍵盤…", "キーを押す…") : T("請按手掣…", "ボタンを押す…")) : Called(c, now[i, c]); box[i, c].BackColor = w ? Color.LightYellow : SystemColors.Window; } }
    void Load_() {
        filling = true;
        for (int i = 0; i < ROWS.Length; i++) { now[i, 0] = Read("keys", (string)ROWS[i][0], (int)ROWS[i][2], 0x1ff); now[i, 1] = Read("pad", (string)ROWS[i][0], (int)ROWS[i][3], 101); }
        layout.SelectedIndex = Read("game", "wide", 0, 1); size.SelectedIndex = Read("game", "size", 0, 5); language.SelectedIndex = Read("game", "japanese", 0, 1);
        smooth.Checked = Read("game", "smooth", 1, 1) == 1; cards.Checked = Read("game", "sharpcards", 1, 1) == 1; volume.Value = Read("game", "volume", 100, 100);
        filling = false; Changed(); Wait(-1, 0);
    }
    void Changed() { cards.Enabled = language.SelectedIndex == 0 && File.Exists(Path.Combine(DIR, "cards-hd.dat")); percent.Text = volume.Value + "%"; }
    void Save(string name, int v) { if (!filling) { Write("game", name, v); Changed(); } }

    System.Collections.Generic.List<int> Held() {
        var l = new System.Collections.Generic.List<int>(); if (pad == IntPtr.Zero) return l;
        for (int i = 0; i < 26; i++) if (SDL_GetGamepadButton(pad, i)) l.Add(i);
        for (int i = 0; i < 2; i++) if (SDL_GetGamepadAxis(pad, 4 + i) > 12000) l.Add(100 + i);
        return l;
    }
    void Tick() {
        SDL_PumpEvents();
        if (pad != IntPtr.Zero && !SDL_GamepadConnected(pad)) { SDL_CloseGamepad(pad); pad = IntPtr.Zero; }
        if (pad == IntPtr.Zero) { int n; IntPtr ids = SDL_GetGamepads(out n); if (ids != IntPtr.Zero) { if (n > 0) pad = SDL_OpenGamepad((uint)Marshal.ReadInt32(ids)); SDL_free(ids); } }
        string s = T("手掣：", "コントローラー："); if (pad == IntPtr.Zero) s += T("未連接", "未接続"); else { IntPtr p = SDL_GetGamepadName(pad); s += p == IntPtr.Zero ? T("已連接", "接続中") : Marshal.PtrToStringAnsi(p); }
        if (padName.Text != s) padName.Text = s;
        var held = Held(); if (row >= 0 && column == 1) foreach (int b in held) if (Array.IndexOf(before, b) < 0) { Put(row, 1, b); Wait(-1, 0); break; }
        before = Array.FindAll(before, held.Contains);
    }
    protected override bool ProcessCmdKey(ref Message m, Keys k) {
        if (row < 0 || (m.Msg != 0x100 && m.Msg != 0x104)) return base.ProcessCmdKey(ref m, k);
        long l = m.LParam.ToInt64(); int v = (int)(l >> 16 & 255 | (l >> 24 & 1) << 8);
        if (v == 1) Wait(-1, 0); else if (column == 0 && v != 0 && v != 0x0f && v != 0x57) { Put(row, 0, v); Wait(-1, 0); }        // Esc leaves it as it was; Tab and F11 have their own use in the game
        return true;
    }

    static GroupBox Group(string text, Control inside) { var g = new GroupBox {Text = text, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Dock = DockStyle.Fill, Padding = new Padding(10, 6, 10, 8), Margin = new Padding(6)}; inside.Dock = DockStyle.Fill; g.Controls.Add(inside); return g; }
    static TableLayoutPanel Table(int columns) { return new TableLayoutPanel {ColumnCount = columns, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink}; }
    static Label Text_(string s) { return new Label {Text = s, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(3, 6, 12, 6)}; }
    static ComboBox Choice(string name, params string[] items) { var c = new ComboBox {DropDownStyle = ComboBoxStyle.DropDownList, Width = 210, Anchor = AnchorStyles.Left, AccessibleName = name}; c.Items.AddRange(items); return c; }

    Settings(bool inside) {
        SuspendLayout(); Font = new Font(FONT, 10); AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi;
        Text = "GanbaRide 設定"; FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink; Padding = new Padding(6);
        var keys = Table(3); keys.Controls.Add(Text_("")); keys.Controls.Add(Text_(T("鍵盤", "キーボード"))); keys.Controls.Add(Text_(T("手掣", "コントローラー")));
        for (int i = 0; i < ROWS.Length; i++) {
            var name = new FlowLayoutPanel {AutoSize = true, WrapContents = false, Margin = new Padding(0), Anchor = AnchorStyles.Left};
            if (ROWS[i][4] != null) name.Controls.Add(new Label {Text = "●", ForeColor = (Color)ROWS[i][4], AutoSize = true, Margin = new Padding(3, 6, 0, 6)});
            name.Controls.Add(Text_((string)ROWS[i][1])); keys.Controls.Add(name);
            for (int c = 0; c < 2; c++) { int r = i, col = c; var b = new Button {Width = 150, Height = 30, FlatStyle = FlatStyle.Flat, Margin = new Padding(3, 2, 3, 2), AccessibleName = ROWS[i][1] + (c == 0 ? T(" 鍵盤", " キーボード") : T(" 手掣", " コントローラー"))}; b.FlatAppearance.BorderColor = Color.Silver; b.Click += delegate { Wait(r, col); }; box[i, c] = b; keys.Controls.Add(b); }
        }
        padName = Text_(T("手掣：未連接", "コントローラー：未接続")); keys.Controls.Add(padName); keys.SetColumnSpan(padName, 3);
        var hint = Text_(T("按一下要改的格，再按新的鍵。按 Esc 取消。\n手掣的左搖桿也可以控制方向。", "変えたい欄をクリックして、新しいキーを押します。Esc で取り消し。\n左スティックでも方向を操作できます。")); hint.ForeColor = SystemColors.GrayText; keys.Controls.Add(hint); keys.SetColumnSpan(hint, 3);

        layout = Choice(T("螢幕排列", "画面の並び"), T("上下排列", "上下"), T("左右並排", "左右")); layout.SelectedIndexChanged += delegate { Save("wide", layout.SelectedIndex); };
        size = Choice(T("視窗大小", "ウィンドウの大きさ"), T("自動（盡量大）", "自動（できるだけ大きく）"), T("原本大小", "等倍"), T("2 倍", "2倍"), T("3 倍", "3倍"), T("4 倍", "4倍"), T("全螢幕", "全画面")); size.SelectedIndexChanged += delegate { Save("size", size.SelectedIndex); };
        smooth = new CheckBox {Text = T("流暢動作（每秒 60 格）", "なめらかな動き（60fps）"), AutoSize = true}; smooth.CheckedChanged += delegate { Save("smooth", smooth.Checked ? 1 : 0); };
        cards = new CheckBox {Text = T("高清卡片圖 *", "高画質カード *"), AutoSize = true}; cards.CheckedChanged += delegate { Save("sharpcards", cards.Checked ? 1 : 0); };
        language = Choice("Language", "繁體中文", "日本語"); language.SelectedIndexChanged += delegate { if (filling) return; Save("japanese", language.SelectedIndex); again = true; Close(); };
        volume = new TrackBar {Maximum = 100, TickFrequency = 10, LargeChange = 10, Width = 210, AccessibleName = "音量"}; volume.ValueChanged += delegate { Save("volume", volume.Value); };
        percent = Text_("");
        var picture = Table(2); picture.Controls.Add(Text_(T("螢幕排列", "画面の並び"))); picture.Controls.Add(layout); picture.Controls.Add(Text_(T("視窗大小", "ウィンドウの大きさ"))); picture.Controls.Add(size); picture.Controls.Add(smooth); picture.SetColumnSpan(smooth, 2); picture.Controls.Add(cards); picture.SetColumnSpan(cards, 2);
        var sound = Table(2); sound.Controls.Add(volume); sound.Controls.Add(percent);
        var tongue = Table(2); tongue.Controls.Add(Text_(T("語言／言語 *", "言語／語言 *"))); tongue.Controls.Add(language);
        var note = Text_(T("改動會即時儲存，遊戲開著也會跟隨。\n有 * 的項目在下次開始遊戲時生效。\n遊戲中：Tab 轉換螢幕排列，F11 全螢幕。", "変更はすぐに保存され、ゲーム中にも反映されます。\n* の項目は次にゲームを始めたときに反映されます。\nゲーム中：Tab で画面の並び、F11 で全画面。")); note.ForeColor = SystemColors.GrayText;
        var play = new Button {Text = T("開始遊戲", "ゲームスタート"), AutoSize = true, Padding = new Padding(10, 4, 10, 4)}; play.Click += delegate { try { Process.Start(Path.Combine(DIR, File.Exists(Path.Combine(DIR, "arcade.exe")) ? "arcade.exe" : "ganbaride.exe")); } catch (Exception e) { MessageBox.Show(this, T("未能開始遊戲：", "ゲームを開始できません：") + e.Message, Text); } }; if (inside) { play = new Button {Text = T("關閉", "閉じる"), AutoSize = true, Padding = new Padding(10, 4, 10, 4)}; play.Click += delegate { Close(); }; }
        var reset = new Button {Text = T("還原預設", "初期設定に戻す"), AutoSize = true, Padding = new Padding(10, 4, 10, 4)}; reset.Click += delegate { if (MessageBox.Show(this, T("將所有設定還原為預設值？", "すべての設定を初期設定に戻しますか？"), Text, MessageBoxButtons.OKCancel) == DialogResult.OK) { bool was = Ja; foreach (string p in new[] {"keys", "pad", "game"}) WritePrivateProfileStringW(p, null, null, FILE); if (was) { again = true; Close(); } else Load_(); } };
        var buttons = new FlowLayoutPanel {AutoSize = true, Anchor = AnchorStyles.Right | AnchorStyles.Bottom}; buttons.Controls.Add(reset); buttons.Controls.Add(play);
        var right = Table(1); foreach (Control c in new Control[] {Group(T("畫面", "画面"), picture), Group(T("聲音", "音"), sound), Group(T("語言／言語", "言語／語言"), tongue), note, buttons}) right.Controls.Add(c);
        var all = Table(2); all.Controls.Add(Group(T("按鍵", "キー"), keys)); all.Controls.Add(right); Controls.Add(all); ResumeLayout(true);
        Load_(); ActiveControl = play;
        FormClosed += delegate { timer.Stop(); if (pad != IntPtr.Zero) SDL_CloseGamepad(pad); pad = IntPtr.Zero; if (sdl) SDL_QuitSubSystem(0x2000); sdl = false; };
        try { LoadLibraryW(Path.Combine(DIR, "SDL3.dll")); SDL_SetMainReady(); sdl = SDL_Init(0x2000); } catch (DllNotFoundException) { }
        timer.Tick += delegate { Tick(); }; if (sdl) timer.Start(); else padName.Text = T("手掣：未能使用（欠 SDL3.dll）", "コントローラー：使えません（SDL3.dll がありません）");
        Deactivate += delegate { Wait(-1, 0); };
    }
    [STAThread] static void Main() { Environment.CurrentDirectory = DIR; Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false); for (Settings s; ;) { Application.Run(s = new Settings(false)); if (!s.again) break; } }
}
