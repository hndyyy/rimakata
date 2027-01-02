#include "text.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "util.h"

const char *const lang_tags[LANG_COUNT] = {"id", "en", "zh-Hans", "zh-Hant"};
const char *const lang_names[LANG_COUNT] = {"Indonesia", "English", "简体中文", "繁體中文"};
static language current = LANG_EN;

static const char *const table[T_COUNT][LANG_COUNT] = {
    [T_SONGS] = {"%d lagu", "%d songs", "%d 首歌", "%d 首歌"},
    [T_FIND] = {"Cari", "Search", "搜索", "搜尋"},
    [T_FIND_HINT] = {"Judul, artis, atau album", "Title, artist or album", "用字母或数字搜索歌曲", "用字母或數字搜尋歌曲"},
    [T_NO_MATCH] = {"Tidak ada yang cocok", "Nothing found", "没有找到", "沒有找到"},
    [T_CARRY_ON] = {"Lanjut otomatis", "Autoplay", "自动续播", "自動續播"},
    [T_CARRY_YES] = {"Lanjut dengan lagu sejenis", "Similar songs will follow", "播完后接着播放相似歌曲", "播完後接著播放相似歌曲"},
    [T_CARRY_NO] = {"Berhenti di akhir daftar", "Stops when the list ends", "列表播完即停止", "清單播完即停止"},
    [T_THEN_ALIKE] = {"Lalu lagu sejenis", "Then similar songs", "之后播放相似歌曲", "之後播放相似歌曲"},
    [T_HELD] = {"Pengisian dibatasi 80%", "Charging stops at 80%", "充电上限为 80%", "充電上限為 80%"},
    [T_HEAT] = {"Pengisian ditunda: suhu", "Too hot or cold to charge", "电池温度不适合充电", "電池溫度不適合充電"},
    [T_WIFI_KEPT] = {"Disimpan untuk cari lirik", "Saved for finding lyrics", "已保存，查找歌词时使用", "已儲存，尋找歌詞時使用"},
    [T_WIFI_BAD] = {"wifi.txt tidak bisa dipakai", "wifi.txt can't be used", "wifi.txt 无法使用", "wifi.txt 無法使用"},
    [T_SHIFT_SONG] = {"Untuk lagu ini", "For this song", "仅此歌曲", "僅此歌曲"},
    [T_SHIFT_FAR] = {"Untuk headphone ini", "For these headphones", "适用于此耳机", "適用於此耳機"},
    [T_LOCK] = {"Kunci layar", "Screen lock", "锁屏", "鎖定畫面"},
    [T_LOCK_OPEN] = {"Geser ke atas", "Swipe up to open", "向上滑动解锁", "向上滑動解鎖"},
    [T_PRIVACY] = {"Lirik & internet", "Lyrics & internet", "歌词与网络", "歌詞與網路"},
    [T_ONLINE] = {"Lirik online", "Online lyrics", "在线歌词", "線上歌詞"},
    [T_ONLINE_SENDS] = {"Kirim judul, artis, dll.", "Title, artist etc.", "发送歌名、艺术家等", "傳送歌名、藝人等"},
    [T_SPARE] = {"Sumber cadangan", "Backup source", "备用来源", "備用來源"},
    [T_SPARE_OFF] = {"Genius, YouTube, dll.", "Genius, YouTube etc.", "Genius、YouTube 等", "Genius、YouTube 等"},
    [T_SPARE_ON] = {"Dicari lewat LRCMux", "Asked through LRCMux", "通过 LRCMux 查找", "透過 LRCMux 尋找"},
    [T_PLAIN] = {"Tanpa waktu, geser sendiri", "Not timed, scroll to read", "无时间轴，请自行滑动", "無時間軸，請自行滑動"},
    [T_PLAIN_ONLY] = {"Belum ada yang sinkron", "No timed lyrics yet", "暂无同步歌词", "目前沒有同步歌詞"},
    [T_DISC_WIFI] = {"Pakai Wi-Fi Disc", "Disc's Wi-Fi", "使用 Disc 的 Wi-Fi", "使用 Disc 的 Wi-Fi"},
    [T_DISC_WIFI_NOTE] = {"Tidak perlu diatur lagi", "No setup needed", "无需重新设置", "不必重新設定"},
    [T_DISC_WIFI_OFF] = {"Pilih di menu Wi-Fi", "Choose one under Wi-Fi", "请在 Wi-Fi 菜单中选择", "請在 Wi-Fi 選單中選擇"},
    [T_ONLINE_OFF] = {"Hanya lirik di kartu", "Only lyrics on the card", "仅使用存储卡中的歌词", "僅使用記憶卡中的歌詞"},
    [T_ALLOWED] = {"Boleh", "Allowed", "允许", "允許"},
    [T_REFUSED] = {"Tidak", "No", "不允许", "不允許"},
    [T_PRIVACY_SUB] = {"Untuk lirik dan pembaruan", "For lyrics and updates", "用于歌词和更新", "用於歌詞和更新"},
    /* The groups of the settings, and what each of them holds. */
    [T_SOUND] = {"Suara", "Sound", "声音", "聲音"},
    [T_SOUND_HOLDS] = {"Crossfeed, jaga telinga", "Crossfeed, hearing care", "Crossfeed、听力保护", "Crossfeed、聽力保護"},
    [T_LOOKS] = {"Tampilan", "Appearance", "外观", "外觀"},
    [T_LOOKS_HOLDS] = {"Warna, huruf, bahasa", "Colour, text, language", "颜色、字号、语言", "顏色、字級、語言"},
    [T_SCREEN] = {"Layar & kunci", "Screen & lock", "屏幕与锁屏", "螢幕與鎖定"},
    [T_SCREEN_HOLDS] = {"Kapan mati dan terkunci", "When it goes off and locks", "何时熄屏和锁定", "何時關閉和鎖定"},
    [T_PRIVACY_HOLDS] = {"Wi-Fi, lirik online", "Wi-Fi, online lyrics", "Wi-Fi、在线歌词", "Wi-Fi、線上歌詞"},
    [T_DEVICE] = {"Disc & bantuan", "Disc & help", "Disc 与帮助", "Disc 與說明"},
    [T_DEVICE_HOLDS] = {"Baterai, kartu, cara pakai", "Battery, card, how to use", "电池、存储卡、使用方法", "電池、記憶卡、使用方法"},
    [T_DARK_AFTER] = {"Layar mati setelah", "Screen off after", "自动熄屏", "自動關閉螢幕"},
    [T_LYRICS_DARK] = {"Saat membaca lirik", "While reading lyrics", "阅读歌词时熄屏", "閱讀歌詞時關閉"},
    [T_NEVER] = {"Tidak mati", "Stays on", "常亮", "保持開啟"},
    [T_LOCK_SHOWS] = {"Lama layar kunci", "Lock screen stays", "锁屏显示时间", "鎖定畫面顯示時間"},
    [T_LOCK_AFTER] = {"Mulai mengunci", "Lock after", "自动锁定", "自動鎖定"},
    [T_AT_ONCE] = {"Langsung", "At once", "立即", "立即"},
    [T_SECONDS] = {"%d detik", "%d sec", "%d 秒", "%d 秒"},
    [T_MINUTES] = {"%d menit", "%d min", "%d 分钟", "%d 分鐘"},
    [T_VOLUME_LIMIT] = {"Batas volume Disc: %d", "Disc volume limit: %d", "Disc 音量上限：%d", "Disc 音量上限：%d"},
    [T_LYRICS_BACK] = {"Latar lirik", "Lyrics background", "歌词背景", "歌詞背景"},
    [T_BACKGROUND] = {"Latar lirik", "Background", "歌词背景", "歌詞背景"}, /* the same in the menu of the lyrics, where there is less room */
    [T_TRANSLATED] = {"Terjemahan lirik", "Lyrics translation", "歌词翻译", "歌詞翻譯"},
    [T_TRANSLATED_SUB] = {"Bila ada di file liriknya", "If the lyrics file has one", "歌词文件中有翻译时", "歌詞檔中有翻譯時"},
    [T_TRANSLATED_BOTH] = {"Dari file atau internet", "From the file or online", "来自文件或网络", "來自檔案或網路"},
    [T_TRANSLATE] = {"Terjemahan online", "Online translation", "在线翻译", "線上翻譯"},
    [T_TRANSLATE_OFF] = {"Sekitar 7 lagu sehari", "About 7 songs a day", "每天约 7 首歌", "每天約 7 首歌"},
    [T_TRANSLATE_LEFT] = {"Sisa jatah hari ini %d%%", "%d%% left for today", "今日剩余额度 %d%%", "今日剩餘額度 %d%%"},
    [T_TRANSLATE_BY] = {"Oleh MyMemory", "By MyMemory", "由 MyMemory 翻译", "由 MyMemory 翻譯"},
    [T_TRANSLATE_BUSY] = {"Sedang diterjemahkan", "Translating…", "正在翻译…", "正在翻譯…"},
    [T_TRANSLATE_OWN] = {"Sudah dalam bahasa ini", "Already in this language", "已是当前语言", "已是目前語言"},
    [T_TRANSLATE_NONE] = {"Tidak ada terjemahan", "No translation found", "没有可用的翻译", "沒有可用的翻譯"},
    [T_TRANSLATE_USED_UP] = {"Habis untuk hari ini", "Used up for today", "今日额度已用完", "今日額度已用完"},
    [T_TRANSLATE_OFFLINE] = {"Tidak ada internet", "No internet", "没有网络连接", "沒有網路連線"},
    [T_TRANSLATE_SERVER] = {"Belum ada jawaban", "No answer yet", "暂无响应", "暫無回應"},
    [T_TRANSLATE_NO_MORE] = {"Jatah terjemahan habis", "Translations used up", "今日翻译额度已用完", "今日翻譯額度已用完"},
    [T_TRANSLATE_LATER] = {"Belum bisa diterjemahkan", "Can't translate for now", "暂时无法翻译", "暫時無法翻譯"},
    [T_LYRICS_SIZE] = {"Ukuran lirik", "Lyrics size", "歌词字号", "歌詞字級"},
    [T_ORDER] = {"Urutkan", "Sort by", "排序方式", "排序方式"},
    [T_BY_NAME] = {"Nama", "Name", "名称", "名稱"},
    [T_BY_TITLE] = {"Judul", "Title", "歌名", "歌名"},
    [T_BY_ARTIST] = {"Artis", "Artist", "艺术家", "藝人"},
    [T_BY_YEAR] = {"Tahun", "Year", "年份", "年份"},
    [T_BY_LATEST] = {"Terbaru", "Latest", "最近添加", "最近加入"},
    [T_BLUETOOTH] = {"Bluetooth", "Bluetooth", "蓝牙", "藍牙"},
    [T_NIGHT] = {"Mode malam", "Night mode", "夜间模式", "夜間模式"},
    [T_NIGHT_HOURS] = {"Menurut jam", "At set hours", "按时段", "依時段"},
    [T_NIGHT_ALWAYS] = {"Selalu", "Always", "始终", "始終"},
    [T_NIGHT_SPAN] = {"Mulai dan sampai", "From and until", "开始和结束", "開始和結束"},
    [T_NIGHT_FROM] = {"Mulai", "From", "开始时间", "開始時間"},
    [T_NIGHT_TO] = {"Sampai", "Until", "结束时间", "結束時間"},
    [T_NIGHT_LIGHT] = {"Kecerahan malam", "Night brightness", "夜间亮度", "夜間亮度"},
    [T_NIGHT_LOOK] = {"Pilih yang masih enak dibaca", "Pick what is still easy to read", "选择仍能看清的亮度", "選擇仍能看清的亮度"},
    [T_NIGHT_CLOCK] = {"Jam belum diketahui.\nPakai Wi-Fi sekali.", "The time isn't known yet.\nUse Wi-Fi once.", "尚不知道时间，\n请连接一次 Wi-Fi。", "尚不知道時間，\n請連接一次 Wi-Fi。"},
    [T_MENU_SIZE] = {"Huruf menu", "Menu text", "菜单字号", "選單字級"},
    [T_MENU_LOOK] = {"Menu jadi sebesar ini", "Menus look like this", "菜单这样显示", "選單這樣顯示"},
    [T_LYRICS_LOOK] = {"Lirik jadi sebesar ini", "Lyrics look like this", "歌词这样显示", "歌詞這樣顯示"},
    [T_SIZES] = {"Normal", "Normal", "标准", "標準"},
    [T_SIZES + 1] = {"Besar", "Large", "大", "大"},
    [T_SIZES + 2] = {"Paling besar", "Largest", "特大", "特大"},
    [T_BACK_ALBUM] = {"Warna album", "Album colour", "专辑颜色", "專輯顏色"},
    [T_BACK_PICTURE] = {"Sampul", "Cover", "封面", "封面"},
    [T_BACK_BLACK] = {"Hitam", "Black", "黑色", "黑色"},
    [T_BATTERY] = {"Baterai", "Battery", "电池", "電池"},
    [T_CAPACITY] = {"Kesehatan", "Health", "健康度", "健康度"},
    [T_CAPACITY_OF] = {"±%d dari %d mAh", "±%d of %d mAh", "约 %d / %d mAh", "約 %d / %d mAh"},
    [T_CAPACITY_UNKNOWN] = {"Isi 20% untuk mengukur", "Charge 20% to measure", "充电 20% 后可测量", "充電 20% 後可測量"},
    [T_CAPACITY_COUNTS] = {"Mengukur, %d dari %d%%", "Measuring, %d of %d%%", "测量中，%d / %d%%", "測量中，%d / %d%%"},
    [T_PLAYS_DARK] = {"Musik, layar mati", "Music, screen off", "熄屏播放", "關閉螢幕播放"},
    [T_HOURS] = {"%s jam", "%s h", "%s 小时", "%s 小時"},
    [T_PLAYS_TAKES] = {"%s, %s%%/jam", "%s, %s%%/h", "%s，每小时 %s%%", "%s，每小時 %s%%"},
    [T_PLAYS_UNKNOWN] = {"Putar 10 menit untuk mengukur", "Play 10 minutes to measure", "播放 10 分钟后可测量", "播放 10 分鐘後可測量"},
    [T_PLAYS_COUNTS] = {"Mengukur, %d dari %d menit", "Measuring, %d of %d min", "测量中，%d / %d 分钟", "測量中，%d / %d 分鐘"},
    [T_WIRED] = {"Kabel", "Cable", "有线", "有線"},
    [T_CELL_GOOD] = {"Masih sehat", "In good shape", "状态良好", "狀態良好"},
    [T_CELL_WORN] = {"Mulai menurun, masih wajar", "Worn a little, as expected", "略有老化，属正常", "略有老化，屬正常"},
    [T_CELL_OLD] = {"Sudah menurun", "Worn out", "已明显老化", "已明顯老化"},
    [T_STATE] = {"Laporan pengukur", "The gauge says", "电量计报告", "電量計回報"},
    [T_STATE_GOOD] = {"Baik", "Good", "良好", "良好"},
    [T_HEAT_IS] = {"Suhu", "Temperature", "温度", "溫度"},
    [T_HEAT_FINE] = {"Normal", "Normal", "正常", "正常"},
    [T_HEAT_HIGH] = {"Hangat, beri jeda", "Warm, keep it cool", "偏热，请远离热源", "偏熱，請遠離熱源"},
    [T_HEAT_LOW] = {"Dingin, cepat habis", "Cold, it runs out sooner", "偏冷，耗电更快", "偏冷，耗電更快"},
    [T_VOLTS] = {"Tegangan", "Voltage", "电压", "電壓"},
    [T_FLOWS_IN] = {"Arus masuk", "Flows in", "充电电流", "充電電流"},
    [T_FLOWS_OUT] = {"Arus terpakai", "In use", "放电电流", "放電電流"},
    [T_CYCLES] = {"Siklus isi", "Charge cycles", "充电循环", "充電循環"},
    [T_LIMIT] = {"Batas isi", "Charge limit", "充电上限", "充電上限"},
    [T_LIMIT_WHERE] = {"Diatur di Settings Disc", "Set in the Disc's Settings", "在 Disc 设置中更改", "在 Disc 設定中更改"},
    [T_FETCH] = {"Unduh lirik", "Download lyrics", "下载歌词", "下載歌詞"},
    [T_FETCH_ALL] = {"Unduh lirik semua lagu", "Lyrics for all songs", "下载全部歌词", "下載全部歌詞"},
    [T_FETCH_NOTE] = {"Yang sudah ada dilewati. Judul, artis, album, dan durasi dikirim ke %s.", "Existing ones are skipped. Title, artist, album and length are sent to %s.", "已有的会跳过。歌名、艺术家、专辑和时长会发送到 %s。", "已有的會略過。歌名、藝人、專輯和長度會傳送到 %s。"},
    [T_FETCH_CHECKS] = {"Memeriksa %d dari %d lagu", "Checking %d of %d songs", "正在检查第 %d 首，共 %d 首", "正在檢查第 %d 首，共 %d 首"},
    [T_FETCH_COUNT] = {"%d dari %d lagu\n%d ditemukan", "%d of %d songs\n%d found", "第 %d 首，共 %d 首\n找到 %d 首", "第 %d 首，共 %d 首\n找到 %d 首"},
    [T_FETCH_RESULT] = {"%d lirik baru\n%d sudah ada\n%d tidak ditemukan", "%d new\n%d already there\n%d not found", "新增 %d 首\n已有 %d 首\n未找到 %d 首", "新增 %d 首\n已有 %d 首\n找不到 %d 首"},
    [T_FETCH_NEW] = {"%d lirik baru diunduh", "%d lyrics downloaded", "已下载 %d 首歌词", "已下載 %d 首歌詞"},
    [T_FETCH_NONE] = {"Tidak ada lirik baru", "No new lyrics", "没有新歌词", "沒有新歌詞"},
    [T_FETCH_WIFI] = {"Sambungkan dulu untuk mengunduh lirik.", "Connect first to download lyrics.", "请先连接网络，再下载歌词。", "請先連接網路，再下載歌詞。"},
    [T_FETCH_LATER] = {"%d lirik sudah tersimpan. Sisanya bisa dilanjutkan.", "%d saved so far. You can go on with the rest.", "已保存 %d 首歌词，其余可以继续下载。", "已儲存 %d 首歌詞，其餘可以繼續下載。"},
    [T_FETCH_STOPPED] = {"Unduhan lirik terhenti", "Lyrics download stopped", "歌词下载已停止", "歌詞下載已停止"},
    [T_ARRANGE] = {"Atur urutan", "Change order", "调整顺序", "調整順序"},
    [T_ARRANGE_HINT] = {"Tarik gagang di kanan", "Drag by the handle", "拖动右侧手柄", "拖曳右側把手"},
    [T_REMOVE_QUEUE] = {"Keluarkan dari antrean", "Remove from queue", "从队列移除", "從佇列移除"},
    [T_UNDO] = {"Urungkan", "Undo", "撤销", "復原"},
    [T_ABOUT] = {"Tentang Rimakata", "About Rimakata", "关于 Rimakata", "關於 Rimakata"},
    [T_VERSION] = {"Versi %s", "Version %s", "版本 %s", "版本 %s"},
    [T_LICENCE] = {"Lisensi MIT", "MIT licence", "MIT 许可证", "MIT 授權條款"},
    [T_LOOK_NEWER] = {"Cek pembaruan", "Check for updates", "检查更新", "檢查更新"},
    [T_LOOKING] = {"Memeriksa…", "Checking…", "正在检查…", "正在檢查…"},
    [T_NEWEST] = {"Ini versi terbaru", "You're up to date", "已是最新版本", "已是最新版本"},
    [T_NEWER] = {"Versi %s tersedia", "Version %s is available", "有新版本 %s", "有新版本 %s"},
    [T_UPDATE] = {"Perbarui", "Update", "更新", "更新"},
    [T_LOADING] = {"Mengunduh versi %s", "Downloading %s", "正在下载 %s", "正在下載 %s"},
    [T_OPENING] = {"Membuka versi baru…", "Opening the new version…", "正在打开新版本…", "正在開啟新版本…"},
    [T_FOLDERS] = {"Folder", "Folders", "文件夹", "資料夾"},
    [T_ONE_ARTIST] = {"Artis", "Artist", "艺术家", "藝人"}, /* what one row is */
    [T_ONE_GENRE] = {"Genre", "Genre", "流派", "曲風"},
    [T_ONE_LIST] = {"Playlist", "Playlist", "歌单", "歌單"},
    [T_ONE_FOLDER] = {"Folder", "Folder", "文件夹", "資料夾"},
    [T_GO_FOLDER] = {"Buka folder", "Go to folder", "查看文件夹", "查看資料夾"},
    [T_GOES_ON_FROM] = {"Dilanjutkan dari %s", "Continues from %s", "从 %s 继续播放", "從 %s 繼續播放"},
    [T_FROM_START] = {"Dari awal, tadi di %s", "Restarted, was at %s", "从头播放，刚才在 %s", "從頭播放，剛才在 %s"},
    [T_INSTALLED] = {"Rimakata %s terpasang", "Rimakata %s installed", "已更新到 Rimakata %s", "已更新到 Rimakata %s"},
    [T_NEWS] = {"Yang baru", "What's new", "新功能", "新功能"},
    [T_NOTICE] = {"Kabar versi baru", "News of updates", "新版本提醒", "新版本提醒"},
    [T_NOTICE_SUB] = {"Cek GitHub sekali sehari", "Checks GitHub daily", "每天查看一次 GitHub", "每天查看一次 GitHub"},
    [T_NO_WIFI_KNOWN] = {"Belum ada Wi-Fi yang tersimpan", "No Wi-Fi saved yet", "尚未保存 Wi-Fi", "尚未儲存 Wi-Fi"},
    [T_GITHUB_SILENT] = {"GitHub tidak menjawab", "GitHub isn't responding", "GitHub 没有响应", "GitHub 沒有回應"},
    [T_NOT_GENUINE] = {"Unduhannya tidak cocok, jadi tidak dipasang", "The download didn't match, so it wasn't installed", "下载内容不匹配，未安装", "下載內容不符，未安裝"},
    [T_CARD_CLOSED] = {"Kartu TF tidak bisa ditulis", "The TF card can't be written", "TF 卡无法写入", "TF 卡無法寫入"},
    [T_SHIFT_HINT] = {"− lebih awal, + lebih lambat", "− sooner, + later", "− 提前，+ 延后", "− 提前，+ 延後"},
    [T_CHARGE] = {"Isi baterai", "Charge battery", "给电池充电", "為電池充電"},
    [T_SONG1] = {"1 lagu", "1 song", "1 首歌", "1 首歌"},
    [T_NO_TITLE] = {"Tanpa judul", "Untitled", "无标题", "無標題"},
    [T_NO_ARTIST] = {"Artis tidak diketahui", "Unknown artist", "未知艺术家", "未知藝人"},
    [T_NO_ALBUM] = {"Album tanpa nama", "Unnamed album", "未命名专辑", "未命名專輯"},
    [T_PICK_WIFI] = {"Pilih Wi-Fi", "Choose Wi-Fi", "选择 Wi-Fi", "選擇 Wi-Fi"},
    [T_PICK_FILE] = {"Pilih file lirik", "Choose a lyrics file", "选择歌词文件", "選擇歌詞檔案"},
    [T_SAVED] = {"Tersimpan", "Saved", "已保存", "已儲存"},
    [T_WEAK] = {"Lemah", "Weak", "信号弱", "訊號弱"},
    [T_MATCH] = {"Cocok", "Match", "匹配", "相符"},
    [T_OPEN] = {"Terbuka", "Open", "开放", "開放"},
    [T_UNSUPPORTED] = {"Tidak didukung", "Not supported", "不支持", "不支援"},
    [T_SETTINGS] = {"Pengaturan", "Settings", "设置", "設定"},
    [T_LANGUAGE] = {"Bahasa", "Language", "语言", "語言"},
    [T_COLOR] = {"Warna menu", "Menu colour", "菜单颜色", "選單顏色"},
    [T_COLORS] = {"Koral", "Coral", "珊瑚", "珊瑚"},
    [T_COLORS + 1] = {"Jingga", "Tangerine", "橘橙", "橘橙"},
    [T_COLORS + 2] = {"Madu", "Honey", "蜂蜜", "蜂蜜"},
    [T_COLORS + 3] = {"Limau", "Lime", "青柠", "青檸"},
    [T_COLORS + 4] = {"Mint", "Mint", "薄荷", "薄荷"},
    [T_COLORS + 5] = {"Langit", "Sky", "天蓝", "天藍"},
    [T_COLORS + 6] = {"Lavender", "Lavender", "薰衣草", "薰衣草"},
    [T_COLORS + 7] = {"Perak", "Silver", "银白", "銀白"},
    [T_FOLLOW] = {"Ikuti sistem", "Follow system", "跟随系统", "跟隨系統"},
    [T_CHECK] = {"Cek perangkat", "Device check", "设备检查", "裝置檢查"},
    [T_LEAVE_AGAIN] = {"Ketuk lagi untuk keluar", "Tap again to leave", "再点一次退出", "再點一次離開"},
    [T_EXIT] = {"Keluar ke player Disc", "Back to Disc player", "返回 Disc 播放器", "返回 Disc 播放器"},
    [T_JOIN] = {"Sambung", "Connect", "连接", "連線"},
    [T_SHORT_PASSWORD] = {"Sandi 8 sampai 63 karakter", "Use 8 to 63 characters", "密码为 8 至 63 个字符", "密碼為 8 至 63 個字元"},
    [T_PASSWORD] = {"Sandi Wi-Fi", "Wi-Fi password", "Wi-Fi 密码", "Wi-Fi 密碼"},
    [T_SAVE_REPORT] = {"Simpan laporan", "Save report", "保存报告", "儲存報告"},
    [T_REPORT_SAVING] = {"Menyimpan…", "Saving…", "正在保存…", "正在儲存…"},
    [T_REPORT_SAVED] = {"Tersimpan di kartu TF", "Saved to the TF card", "已保存到 TF 卡", "已儲存到 TF 卡"},
    [T_CAREFUL] = {"Dibuka dengan mode aman", "Opened in safe mode", "已用安全模式打开", "已用安全模式開啟"},
    [T_SONG_INFO] = {"Info lagu", "Song info", "歌曲信息", "歌曲資訊"},
    [T_SHARE] = {"Bagikan", "Share", "分享", "分享"},
    [T_SHARE_MORE] = {"Geser: kartu lain", "Swipe: other cards", "左右滑动切换卡片", "左右滑動切換卡片"},
    [T_SHARE_ROWS] = {"Geser naik: baris lain", "Swipe up: other lines", "上滑切换歌词", "上滑切換歌詞"},
    [T_QUALITY_LOSSY] = {"Lossy", "Lossy", "有损", "有損"},
    [T_QUALITY_CD] = {"Lossless, setara CD", "Lossless, CD quality", "无损 CD 音质", "無損 CD 音質"},
    [T_QUALITY_LOSSLESS] = {"Lossless", "Lossless", "无损", "無損"},
    [T_QUALITY_HIRES] = {"Lossless, Hi-Res", "Lossless, Hi-Res", "无损 Hi-Res", "無損 Hi-Res"},
    [T_DEPTH] = {"Bit depth", "Bit depth", "位深", "位元深度"},
    [T_RATE] = {"Sample rate", "Sample rate", "采样率", "取樣率"},
    [T_BITRATE] = {"Bitrate", "Bitrate", "比特率", "位元率"},
    [T_CHANNELS] = {"Kanal", "Channels", "声道", "聲道"},
    [T_COMPRESSION] = {"Rasio kompresi", "Compression", "压缩率", "壓縮率"},
    [T_LENGTH] = {"Durasi", "Length", "时长", "時長"},
    [T_SIZE] = {"Ukuran file", "File size", "文件大小", "檔案大小"},
    [T_OUTPUT] = {"Keluaran", "Output", "输出", "輸出"},
    [T_CHANGED] = {"Pemrosesan", "Processing", "处理", "處理"},
    [T_UNCHANGED] = {"Tidak ada", "None", "无", "無"},
    [T_AVERAGE] = {"rata-rata", "average", "平均", "平均"},
    [T_REPORT_FAILED] = {"Kartu TF tidak bisa ditulis", "Can't write to the TF card", "无法写入 TF 卡", "無法寫入 TF 卡"},
    [T_PRESS_KEYS] = {"Tekan dan tahan tiap tombol, kecuali tombol daya", "Press and hold each button except power", "请按住每个按键（电源键除外）", "請按住每個按鍵（電源鍵除外）"},
    [T_RESCAN] = {"Cari lagi", "Scan again", "重新搜索", "重新搜尋"},
    [T_LIKED] = {"Disukai", "Liked", "喜欢", "喜歡"},
    [T_PLAYLISTS] = {"Playlist", "Playlists", "歌单", "歌單"},
    [T_ALBUMS] = {"Album", "Albums", "专辑", "專輯"},
    [T_ARTISTS] = {"Artis", "Artists", "艺术家", "藝人"},
    [T_GENRES] = {"Genre", "Genres", "流派", "曲風"},
    [T_ALL_SONGS] = {"Lagu", "Songs", "歌曲", "歌曲"},
    [T_QUEUE] = {"Antrean", "Queue", "播放队列", "播放佇列"},
    [T_LIKE] = {"Suka", "Like", "喜欢", "喜歡"},
    [T_UNLIKE] = {"Batal suka", "Unlike", "取消喜欢", "取消喜歡"},
    [T_PLAY_NEXT] = {"Putar setelah ini", "Play next", "下一首播放", "下一首播放"},
    [T_ADD_SONGS] = {"Tambah lagu", "Add songs", "添加歌曲", "加入歌曲"},
    [T_FILL_HINT] = {"Ketuk untuk menambah", "Tap to add", "点一下即可添加", "點一下即可加入"},
    [T_ADD_LIST] = {"Tambah ke playlist", "Add to playlist", "添加到歌单", "加入歌單"},
    [T_REMOVE_LIST] = {"Keluarkan dari playlist", "Remove from playlist", "从歌单移除", "從歌單移除"},
    [T_GO_ALBUM] = {"Buka album", "Go to album", "查看专辑", "查看專輯"},
    [T_GO_ARTIST] = {"Buka artis", "Go to artist", "查看艺术家", "查看藝人"},
    [T_LYRICS_FILE] = {"Pilih file lirik", "Choose a lyrics file", "选择歌词文件", "選擇歌詞檔案"},
    [T_NEW_LIST] = {"Playlist baru", "New playlist", "新建歌单", "新增歌單"},
    [T_MONTHS] = {"Rangkuman bulanan", "Monthly summary", "每月总结", "每月總結"},
    [T_MONTH_LATELY] = {"Belakangan ini", "Lately", "最近", "最近"},
    [T_MONTH_PLAYED] = {"%d lagu diputar", "%d songs played", "播放了 %d 首歌", "播放了 %d 首歌"},
    [T_MONTH_PLAYED1] = {"%d lagu diputar", "%d song played", "播放了 %d 首歌", "播放了 %d 首歌"},
    [T_MONTH_FAVORITE] = {"Paling sering: %s", "Mostly %s", "最常听：%s", "最常聽：%s"},
    [T_BOTH] = {"%s, %s", "%s, %s", "%s，%s", "%s，%s"},
    [T_LATEST] = {"Baru ditambahkan", "Recently added", "最近添加", "最近加入"},
    [T_OFTEN] = {"Sering diputar", "Most played", "最常播放", "最常播放"},
    [T_OFTEN_FILLS] = {"Terisi dari yang kamu putar", "Fills up as you listen", "根据播放次数自动生成", "依播放次數自動產生"},
    [T_RENAME] = {"Ganti nama", "Rename", "重命名", "重新命名"},
    [T_NAME_TAKEN] = {"Nama itu sudah dipakai", "That name is taken", "该名称已被使用", "該名稱已被使用"},
    [T_LIST_NAME] = {"Nama playlist", "Playlist name", "歌单名称", "歌單名稱"},
    [T_SAVE] = {"Simpan", "Save", "保存", "儲存"},
    [T_DELETE_LIST] = {"Hapus playlist", "Delete playlist", "删除歌单", "刪除歌單"},
    [T_ADDED] = {"Masuk ke %s", "Added to %s", "已添加到 %s", "已加入 %s"},
    [T_LIKED_NOW] = {"Masuk ke Disukai", "Added to Liked", "已添加到喜欢", "已加入喜歡"},
    [T_UNLIKED_NOW] = {"Keluar dari Disukai", "Removed from Liked", "已取消喜欢", "已取消喜歡"},
    [T_NEXT_NOW] = {"Diputar setelah ini", "Playing next", "将在下一首播放", "將在下一首播放"},
    [T_REMOVED] = {"Sudah dikeluarkan", "Removed", "已移除", "已移除"},
    [T_NO_GENRE] = {"Tanpa genre", "No genre", "无流派", "無曲風"},
    [T_SHUFFLE_ON] = {"Acak menyala", "Shuffle on", "随机播放", "隨機播放"},
    [T_SHUFFLE_OFF] = {"Acak mati", "Shuffle off", "顺序播放", "順序播放"},
    [T_REPEAT_OFF] = {"Ulangi mati", "Repeat off", "关闭循环", "關閉循環"},
    [T_REPEAT_ALL] = {"Ulangi semua", "Repeat all", "列表循环", "清單循環"},
    [T_REPEAT_ONE] = {"Ulangi lagu ini", "Repeat this song", "单曲循环", "單曲循環"},
    [T_OFF] = {"Mati", "Off", "关闭", "關閉"},
    [T_ON] = {"Nyala", "On", "开启", "開啟"},
    [T_STARTING] = {"Menyalakan…", "Starting…", "正在开启…", "正在開啟…"},
    [T_PAIRING] = {"Nyalakan mode pairing dulu", "Turn on pairing mode first", "请先开启耳机的配对模式", "請先開啟耳機的配對模式"},
    [T_NO_LINK_HOW] = {"Mode pairing sudah nyala?", "Is pairing mode on?", "请确认已开启配对模式", "請確認已開啟配對模式"},
    [T_FIND_DEVICES] = {"Cari perangkat", "Find devices", "搜索设备", "搜尋裝置"},
    [T_RATING] = {"Bintang", "Rating", "评分", "評分"},
    [T_RATING_NONE] = {"Tanpa bintang", "No stars", "未评分", "未評分"},
    [T_STARRED] = {"Berbintang", "Starred", "已评分", "已評分"},
    [T_COLD] = {"Lama tak diputar", "Not played lately", "很久没听", "很久沒聽"},
    [T_MONTH_YEAR] = {"Tahun %d", "Year %d", "%d 年", "%d 年"},
    [T_PREAMP] = {"Tingkat suara", "Sound level", "音量增益", "音量增益"},
    [T_REPLAYGAIN] = {"ReplayGain", "ReplayGain", "ReplayGain", "ReplayGain"},
    [T_RG_TAGS] = {"Ikut tag", "From the tags", "按标签", "依標籤"},
    [T_FROM_CARD] = {"Dari kartu", "From the card", "来自存储卡", "來自記憶卡"},
    [T_IMPORT] = {"Impor .m3u", "Import .m3u", "导入 .m3u", "匯入 .m3u"},
    [T_EXPORT] = {"Ekspor .m3u", "Export .m3u", "导出 .m3u", "匯出 .m3u"},
    [T_BACKUP] = {"Buat cadangan", "Make a backup", "创建备份", "建立備份"},
    [T_RESTORE] = {"Pulihkan", "Restore", "恢复备份", "還原備份"},
    [T_BACKUP_DONE] = {"Cadangan dibuat", "Backup written", "已创建备份", "已建立備份"},
    [T_RESTORE_DONE] = {"%d file dipulihkan. Mulai ulang Rimakata.", "%d files restored. Open Rimakata again.", "已恢复 %d 个文件，请重新打开 Rimakata。", "已還原 %d 個檔案，請重新開啟 Rimakata。"},
    [T_LISTENBRAINZ] = {"ListenBrainz", "ListenBrainz", "ListenBrainz", "ListenBrainz"},
    [T_LB_READY] = {"Terkirim sendiri", "Sends by itself", "自动发送", "自動傳送"},
    [T_LB_NONE] = {"Taruh listenbrainz.txt di apps/rimakata", "Put listenbrainz.txt in apps/rimakata", "将 listenbrainz.txt 放在 apps/rimakata", "將 listenbrainz.txt 放在 apps/rimakata"},
    [T_SAVE_OFFSET] = {"Simpan offset ke file", "Write offset to the file", "把偏移写入文件", "把偏移寫入檔案"},
    [T_SAVED_OFFSET] = {"Offset disimpan ke .lrc", "Offset written to the .lrc", "偏移已写入 .lrc", "偏移已寫入 .lrc"},
    [T_IMPORTED] = {"%d playlist dibuat", "%d playlists made", "已创建 %d 个播放列表", "已建立 %d 個播放清單"},
    [T_RG_ALBUM] = {"Album", "Album", "专辑", "專輯"},
    [T_RG_ALBUM_ONLY] = {"Hanya gain lagu yang dipakai", "Only the song's gain is used", "仅使用单曲增益", "僅使用單曲增益"},
    [T_FONT] = {"Huruf", "Font", "字体", "字體"},
    [T_CUSTOM_FONT] = {"Huruf dari kartu", "Font from the card", "存储卡字体", "記憶卡字體"},
    [T_BUILTIN] = {"Bawaan", "Built-in", "内置", "內建"},
    [T_RED_HAT] = {"Red Hat Display", "Red Hat Display", "Red Hat Display", "Red Hat Display"},
    [T_FONT_HINT] = {"Taruh .ttf di fonts/custom.ttf pada kartu", "Put a .ttf in fonts/custom.ttf on the card", "将 .ttf 放在卡上的 fonts/custom.ttf", "將 .ttf 放在卡上的 fonts/custom.ttf"},
    [T_CUSTOM_COLOR] = {"Warna sendiri", "Custom colours", "自定义颜色", "自訂顏色"},
    [T_CUSTOM_GROUND] = {"Latar", "Background", "背景", "背景"},
    [T_CUSTOM_INK] = {"Teks", "Text", "文字", "文字"},
    [T_CUSTOM_ACCENT] = {"Aksen", "Accent", "强调色", "強調色"},
    [T_CUSTOM_DIM] = {"Redup", "Dim", "暗色", "暗色"},
    [T_BACK_COLOR] = {"Warna tema", "Theme colour", "主题色", "主題色"},
    [T_BACK_PHOTO] = {"Foto", "Photo", "照片", "照片"},
    [T_STORAGE] = {"Penyimpanan", "Storage", "存储空间", "儲存空間"},
    [T_TF_CARD] = {"Kartu TF", "TF card", "TF 卡", "TF 卡"},
    [T_LEFT] = {"tersisa", "free", "可用", "可用"},
    [T_LEFT_IS] = {"sisa %s", "%s free", "剩余 %s", "剩餘 %s"},
    [T_LEFT_OF] = {"sisa %s dari %s", "%s free of %s", "剩余 %s，共 %s", "剩餘 %s，共 %s"},
    [T_USED_OF] = {"%s terpakai dari %s", "%s of %s used", "已用 %s，共 %s", "已使用 %s，共 %s"},
    [T_MUSIC] = {"Musik", "Music", "音乐", "音樂"},
    [T_NOT_MUSIC] = {"Lainnya", "Other", "其他", "其他"},
    [T_DISC_MEMORY] = {"Memori Disc", "Disc memory", "机身存储", "內部儲存空間"},
    [T_COUNTING] = {"Menghitung…", "Counting…", "正在计算…", "正在計算…"},
    [T_CARD_UNREAD] = {"Kartu TF tidak terbaca", "The TF card can't be read", "无法读取 TF 卡", "無法讀取 TF 卡"},
    [T_LIST_UNREAD] = {"Playlist tidak terbaca", "This playlist can't be read", "无法读取该歌单", "無法讀取該歌單"},
    [T_FINDING] = {"Mencari…", "Searching…", "正在搜索…", "正在搜尋…"},
    [T_CONNECTING] = {"Menyambungkan…", "Connecting…", "正在连接…", "正在連線…"},
    [T_CONNECTED] = {"Tersambung", "Connected", "已连接", "已連線"},
    [T_BT_FAILED] = {"Bluetooth gagal menyala", "Bluetooth didn't start", "蓝牙无法开启", "藍牙無法開啟"},
    [T_BT_NO_LINK] = {"Gagal tersambung", "Couldn't connect", "连接失败", "連線失敗"},
    [T_BT_LOST] = {"Bluetooth terputus", "Bluetooth disconnected", "蓝牙已断开", "藍牙已中斷"},
    [T_BT_SOON] = {"Nanti tersambung sendiri", "Will connect by itself", "稍后会自动连接", "稍後會自動連線"},
    [T_BT_WAITS] = {"Menunggu headphone…", "Waiting for headphones…", "正在等待耳机…", "正在等待耳機…"},
    [T_CANCEL] = {"Batal", "Cancel", "取消", "取消"},
    [T_USB_LOST] = {"DAC USB terputus", "USB DAC disconnected", "USB DAC 已断开", "USB DAC 已中斷"},
    [T_USB_NONE] = {"Belum terbaca", "Not found yet", "未检测到", "未偵測到"},
    [T_FROM_DISC] = {"Setelan dari Disc", "From the Disc", "来自 Disc 的设置", "來自 Disc 的設定"},
    [T_CHANGE_ON_DISC] = {"Ubah di Settings milik Disc", "Change these in Disc Settings", "请在 Disc 的设置中修改", "請在 Disc 的設定中修改"},
    [T_BATTERY_LOW] = {"Baterai tinggal %d%%", "Battery at %d%%", "电量剩余 %d%%", "電量剩餘 %d%%"},
    [T_NAP] = {"Timer tidur", "Sleep timer", "睡眠定时", "睡眠定時"},
    [T_NAP_END] = {"Akhir lagu ini", "End of this song", "播完本曲", "播完本曲"},
    [T_NAP_MINUTES] = {"%d mnt", "%d min", "%d 分钟", "%d 分鐘"},
    [T_NAP_SET] = {"Berhenti dalam %d mnt", "Stops in %d min", "%d 分钟后停止", "%d 分鐘後停止"},
    [T_NAP_AFTER] = {"Berhenti setelah lagu ini", "Stops after this song", "播完本曲后停止", "播完本曲後停止"},
    [T_NAP_OFF] = {"Timer tidur mati", "Sleep timer off", "已关闭睡眠定时", "已關閉睡眠定時"},
    [T_EARS] = {"Jaga telinga", "Hearing care", "听力保护", "聽力保護"},
    [T_EARS_REST] = {"Ingatkan istirahat", "Break reminder", "休息提醒", "休息提醒"},
    [T_EARS_USB] = {"Jaga volume USB", "USB volume guard", "USB 音量保护", "USB 音量保護"},
    [T_EARS_TIME] = {"Mendengarkan %d mnt", "Listening for %d min", "已聆听 %d 分钟", "已聆聽 %d 分鐘"},
    [T_EARS_NOW] = {"Istirahatkan telinga dulu", "Give your ears a break", "让耳朵休息一下", "讓耳朵休息一下"},
    [T_NAP_DONE] = {"Timer tidur selesai", "Sleep timer ended", "睡眠定时结束", "睡眠定時結束"},
    [T_NAP_LAST] = {"Sebentar lagi Disc mati", "The Disc turns off soon", "Disc 即将关机", "Disc 即將關機"},
    [T_NAP_THEN] = {"Setelah itu Disc mati", "Then the Disc turns off", "结束后 Disc 关机", "結束後 Disc 關機"},
    [T_OFF_AFTER] = {"Mati otomatis", "Auto power-off", "自动关机", "自動關機"},
    [T_LIKE_DISC] = {"Ikuti Disc", "Like the Disc", "跟随 Disc", "跟隨 Disc"},
    [T_ALIKE] = {"Mirip", "Similar", "近似", "近似"},
    [T_ALIKE_NOTE] = {"Mirip: kurva buatan Rimakata", "Similar: Rimakata's own curve", "近似：Rimakata 自制曲线", "近似：Rimakata 自製曲線"},
    [T_EQ] = {"Equalizer", "Equalizer", "均衡器", "等化器"},
    [T_CROSS_NOTE] = {"Headphone serasa speaker", "Headphones, like speakers", "让耳机听感更像音箱", "讓耳機聽感更像喇叭"},
    [T_CONVERTED] = {"Konversi", "Conversion", "转换", "轉換"},
    [T_FROM_DSD] = {"DSD jadi PCM", "DSD to PCM", "DSD 转 PCM", "DSD 轉 PCM"},
    [T_CROSS_LIGHT] = {"Ringan", "Light", "轻", "輕"},
    [T_CROSS_MEDIUM] = {"Sedang", "Medium", "中", "中"},
    [T_CROSS_STRONG] = {"Kuat", "Strong", "强", "強"},
    [T_BALANCE] = {"Balance", "Balance", "声道平衡", "聲道平衡"},
    [T_CENTER] = {"Tengah", "Centre", "居中", "置中"},
    [T_FILTER] = {"Filter DAC", "DAC filter", "DAC 滤波", "DAC 濾波"},
    [T_MAX_VOLUME] = {"Volume maks.", "Max volume", "最大音量", "最大音量"},
    [T_KEY_ONCE] = {"Tekan +/−", "Press +/−", "单按 +/−", "單按 +/−"},
    [T_KEY_TWICE] = {"Tekan 2 kali", "Press twice", "双击 +/−", "按兩下 +/−"},
    [T_KEY_HOLD] = {"Tahan +/−", "Hold", "长按 +/−", "長按 +/−"},
    [T_KEY_SONG] = {"Ganti lagu", "Change song", "切换歌曲", "切換歌曲"},
    [T_KEY_VOLUME] = {"Volume", "Volume", "音量", "音量"},
    [T_UNKNOWN_CURVE] = {"Tidak terbaca", "Can't be read", "无法读取", "無法讀取"},
    [T_RECENT] = {"Terakhir diputar", "Recently played", "最近播放", "最近播放"},
    [T_FOR_THIS] = {"Untuk %s", "For %s", "用于 %s", "用於 %s"},
    [T_FOR_CABLE] = {"Untuk headphone kabel", "For wired headphones", "用于有线耳机", "用於有線耳機"},
    [T_ADDED_MANY] = {"%d lagu ditambahkan", "%d songs added", "已添加 %d 首歌", "已加入 %d 首歌"},
    [T_ALL_IN] = {"Sudah ada di %s", "Already in %s", "已在 %s 中", "已在 %s 中"},
    [T_NEXT_MANY] = {"%d lagu diputar setelah ini", "%d songs play next", "接下来播放 %d 首歌", "接下來播放 %d 首歌"},
    [T_GUIDE] = {"Cara pakai", "How to use", "使用方法", "使用方法"},
    [T_SKIP] = {"Lewati", "Skip", "跳过", "略過"},
    [T_FURTHER] = {"Lanjut", "Next", "下一步", "下一步"},
    [T_FINISH] = {"Selesai", "Done", "完成", "完成"},
    [T_GUIDE_SONG] = {"Ganti lagu", "Change songs", "切换歌曲", "切換歌曲"},
    [T_GUIDE_SONG_HOW] = {"Geser ke samping di layar putar. Geser ke atas untuk melihat lirik.", "Swipe sideways on the player. Swipe up to see the lyrics.", "在播放页面左右滑动。向上滑动可查看歌词。", "在播放頁面左右滑動。向上滑動可查看歌詞。"},
    [T_GUIDE_BACK] = {"Kembali", "Go back", "返回", "返回"},
    [T_GUIDE_BACK_HOW] = {"Geser dari tepi kiri ke kanan, di halaman mana pun.", "Swipe from the left edge to the right, on any page.", "在任意页面从左边缘向右滑动。", "在任意頁面從左邊緣向右滑動。"},
    [T_GUIDE_OPEN] = {"Buka kunci", "Unlock", "解锁", "解鎖"},
    [T_GUIDE_OPEN_HOW] = {"Tombol daya menyalakan layar. Setelah itu, geser ke atas.", "The power key wakes the screen. Then swipe up.", "按电源键点亮屏幕，然后向上滑动。", "按電源鍵點亮螢幕，然後向上滑動。"},
    [T_PURE_MODE] = {"Keluar, lalu di Disc pilih Settings, Working Mode, Pure Music. Setelah itu buka lagi Rimakata.", "Leave, then choose Settings, Working Mode, Pure Music on the Disc and open Rimakata again.", "请退出，在 Disc 的设置中把工作模式设为本地播放，然后重新打开 Rimakata。", "請離開，在 Disc 的設定中把工作模式設為本機播放，然後重新開啟 Rimakata。"},
    [T_SECOND] = {"%s dtk", "%s s", "%s 秒", "%s 秒"},
#define MESSAGE(id, a, b, c, d) [id] = a, [id + 1] = b, [id + 2] = c, [id + 3] = d
#define L(...) {__VA_ARGS__}
#define NONE {"", "", "", ""}
#define OPEN_LRC L("Buka file .lrc", "Open .lrc file", "打开 .lrc 文件", "開啟 .lrc 檔案")
#define RETRY L("Coba lagi", "Try again", "重试", "重試")
#define CANCEL L("Batal", "Cancel", "取消", "取消")
#define CHARGE L("Isi baterai", "Charge battery", "给电池充电", "為電池充電")
    MESSAGE(M_SEARCHING, L("Mencari lirik…", "Finding lyrics…", "正在查找歌词…", "正在尋找歌詞…"),
            L("Mencocokkan judul, artis, dan durasi.", "Matching title, artist and length.", "正在匹配歌名、艺术家和时长。", "正在比對歌名、藝人和長度。"), NONE, NONE),
    MESSAGE(M_CONNECTING, L("Menyambungkan…", "Connecting…", "正在连接…", "正在連線…"),
            L("Musik tetap berjalan.", "Your music keeps playing.", "音乐会继续播放。", "音樂會繼續播放。"), NONE, NONE),
    MESSAGE(M_OFFLINE, L("Tidak ada Wi-Fi", "No Wi-Fi", "没有 Wi-Fi", "沒有 Wi-Fi"),
            L("Sambungkan, atau buka file .lrc di kartu TF.", "Connect, or open an .lrc file on the TF card.", "可连接 Wi-Fi，或打开 TF 卡中的 .lrc 文件。", "可連接 Wi-Fi，或開啟 TF 卡中的 .lrc 檔案。"),
            L("Sambungkan Wi-Fi", "Connect to Wi-Fi", "连接 Wi-Fi", "連接 Wi-Fi"), OPEN_LRC),
    MESSAGE(M_ONLINE_OFF, L("Lirik online mati", "Online lyrics are off", "在线歌词已关闭", "線上歌詞已關閉"),
            L("Lirik tidak dicari di internet.", "Lyrics aren't looked up online.", "不会在网上查找歌词。", "不會在網路上尋找歌詞。"),
            L("Nyalakan", "Turn on", "开启", "開啟"), OPEN_LRC),
    MESSAGE(M_INSTRUMENTAL, L("Instrumental", "Instrumental", "纯音乐", "純音樂"),
            L("Lagu ini tercatat tanpa lirik.", "This song is listed as having no words.", "这首歌被标记为没有歌词。", "這首歌被標記為沒有歌詞。"), OPEN_LRC,
            L("Cari lagi", "Search again", "重新查找", "重新尋找")),
    MESSAGE(M_SPARE, L("Sumber cadangan", "Backup source", "备用来源", "備用來源"),
            L("Kalau lirik sinkronnya belum didapat, judul, artis, album, dan durasi dikirim ke LRCMux (Genius, YouTube, dll.). Waktunya bisa meleset.",
              "If timed lyrics aren't found, title, artist, album and length go to LRCMux (Genius, YouTube etc.). The timing may be off.",
              "没找到同步歌词时，会把歌名、艺术家、专辑和时长发送给 LRCMux（Genius、YouTube 等）。时间可能不准。",
              "沒找到同步歌詞時，會把歌名、藝人、專輯和時長傳送給 LRCMux（Genius、YouTube 等）。時間可能不準。"),
            L("Pakai", "Use it", "使用", "使用"), CANCEL),
    MESSAGE(M_TRANSLATE, L("Terjemahan online", "Online translation", "在线翻译", "線上翻譯"),
            L("Lirik yang kamu buka dikirim ke MyMemory dan disimpan di sana. Gratis tetapi terbatas, sekitar 7 lagu sehari. Hasil mesin, bisa keliru.",
              "Lyrics you open are sent to MyMemory and stored there. Free but limited, about 7 songs a day. Done by machine, so it can be wrong.",
              "你打开的歌词会发送给 MyMemory，并保存在那里。免费但有限额，每天约 7 首歌。机器翻译，可能有误。",
              "你開啟的歌詞會傳送給 MyMemory，並保存在那裡。免費但有限額，每天約 7 首歌。機器翻譯，可能有誤。"),
            L("Pakai", "Use it", "使用", "使用"), CANCEL),
    MESSAGE(M_FETCH, L("Unduh lirik", "Download lyrics", "下载歌词", "下載歌詞"), L("", "", "", ""), L("Mulai", "Start", "开始", "開始"), L("", "", "", "")),
    MESSAGE(M_FETCHING, L("Mengunduh lirik", "Downloading lyrics", "正在下载歌词", "正在下載歌詞"), L("", "", "", ""), L("Hentikan", "Stop", "停止", "停止"), L("", "", "", "")),
    MESSAGE(M_FETCHED, L("Selesai", "All done", "已完成", "已完成"), L("", "", "", ""), L("Oke", "OK", "好", "好"), L("", "", "", "")),
    MESSAGE(M_FETCH_CARD, L("Kartu TF tidak bisa ditulis", "Can't write to the TF card", "无法写入 TF 卡", "無法寫入 TF 卡"), L("Mungkin penuh atau terkunci.", "It may be full or locked.", "可能已满或被锁定。", "可能已滿或被鎖定。"), RETRY, L("", "", "", "")),
    MESSAGE(M_NOT_FOUND, L("Lirik tidak ditemukan", "No lyrics found", "未找到歌词", "找不到歌詞"),
            L("Belum ada lirik yang cocok untuk lagu ini.", "Nothing matches this song yet.", "暂时没有与这首歌匹配的歌词。", "目前沒有與這首歌相符的歌詞。"), OPEN_LRC,
            L("Cari lagi", "Search again", "重新查找", "重新尋找")),
    MESSAGE(M_SERVER, L("Lirik belum bisa dimuat", "Lyrics can't load", "歌词无法加载", "歌詞無法載入"),
            L("Layanan lirik tidak merespons.", "The lyrics service isn't responding.", "歌词服务没有响应。", "歌詞服務沒有回應。"), RETRY, OPEN_LRC),
    MESSAGE(M_WIFI_FAILED, L("Wi-Fi gagal tersambung", "Wi-Fi didn't connect", "Wi-Fi 连接失败", "Wi-Fi 連線失敗"),
            L("Periksa sandi atau dekati router.", "Check the password or move closer to the router.", "请检查密码，或靠近路由器。", "請檢查密碼，或靠近路由器。"),
            RETRY, L("Pilih Wi-Fi", "Choose Wi-Fi", "选择 Wi-Fi", "選擇 Wi-Fi")),
    MESSAGE(M_BAD_LRC, L("File ini tidak bisa dipakai", "This file can't be used", "无法使用此文件", "無法使用此檔案"),
            L("Isinya tidak terbaca sebagai lirik.", "It can't be read as lyrics.", "其中没有可用的歌词。", "其中沒有可用的歌詞。"),
            L("Pilih file lain", "Choose another", "选择其他文件", "選擇其他檔案"), NONE),
    MESSAGE(M_BAD_SONG, L("Lagu ini tidak bisa diputar", "This song can't be played", "无法播放这首歌", "無法播放這首歌"),
            L("Filenya mungkin rusak. Lagu lain tetap aman.", "The file may be damaged. Other songs are fine.", "文件可能已损坏，其他歌曲不受影响。", "檔案可能已損壞，其他歌曲不受影響。"),
            L("Lagu berikutnya", "Next song", "下一首", "下一首"), NONE),
    MESSAGE(M_CARD, L("Kartu TF terlepas", "TF card removed", "TF 卡已取出", "TF 卡已取出"),
            L("Pasang lagi untuk lanjut dari %s.", "Put it back to continue from %s.", "重新插入后从 %s 继续播放。", "重新插入後從 %s 繼續播放。"), NONE, NONE),
    MESSAGE(M_EMPTY, L("Belum ada lagu", "No songs yet", "还没有歌曲", "還沒有歌曲"),
            L("Salin lagu ke kartu TF lewat komputer, lalu buka lagi Rimakata.", "Copy songs to the TF card, then open Rimakata again.", "请用电脑把歌曲复制到 TF 卡，再打开 Rimakata。", "請用電腦把歌曲複製到 TF 卡，再開啟 Rimakata。"),
            L("Keluar", "Exit", "退出", "離開"), NONE),
    MESSAGE(M_SOUND, L("Suara belum siap", "Sound isn't ready", "声音尚未就绪", "聲音尚未就緒"),
            L("Lagunya tidak rusak. Coba sekali lagi.", "The song is fine. Please try again.", "歌曲没有问题，请再试一次。", "歌曲沒有問題，請再試一次。"), RETRY, NONE),
    MESSAGE(M_READING, L("Menyiapkan koleksi…", "Preparing your library…", "正在准备音乐库…", "正在準備音樂庫…"),
            L("%d lagu ditemukan", "%d songs found", "已找到 %d 首歌", "已找到 %d 首歌"), NONE, NONE),
    MESSAGE(M_FINDING_WIFI, L("Mencari Wi-Fi…", "Looking for Wi-Fi…", "正在搜索 Wi-Fi…", "正在搜尋 Wi-Fi…"),
            L("Musik tetap berjalan.", "Your music keeps playing.", "音乐会继续播放。", "音樂會繼續播放。"), NONE, NONE),
    MESSAGE(M_NO_WIFI_NEAR, L("Tidak ada Wi-Fi di sekitar", "No Wi-Fi nearby", "附近没有 Wi-Fi", "附近沒有 Wi-Fi"),
            L("Dekati router, lalu cari lagi.", "Move closer to the router, then scan again.", "请靠近路由器后重新搜索。", "請靠近路由器後重新搜尋。"),
            L("Cari lagi", "Scan again", "重新搜索", "重新搜尋"), NONE),
    MESSAGE(M_NO_FILES, L("Belum ada file .lrc", "No .lrc files yet", "还没有 .lrc 文件", "還沒有 .lrc 檔案"),
            L("Salin ke kartu TF dengan nama yang sama seperti lagunya.", "Copy one to the TF card with the same name as the song.", "请复制到 TF 卡，并与歌曲同名。", "請複製到 TF 卡，並與歌曲同名。"),
            L("Kembali", "Back", "返回", "返回"), NONE),
    MESSAGE(M_NO_LIKES, L("Belum ada yang disukai", "Nothing liked yet", "还没有喜欢的歌曲", "還沒有喜歡的歌曲"),
            L("Ketuk hati di layar putar untuk menyimpan lagu di sini.", "Tap the heart on the player to keep a song here.", "在播放页面点按爱心即可收藏。", "在播放畫面點一下愛心即可收藏。"), NONE, NONE),
    MESSAGE(M_NO_RECENT, L("Belum ada yang diputar", "Nothing played yet", "还没有播放记录", "還沒有播放記錄"),
            L("Album atau playlist yang kamu putar akan muncul di sini.", "Albums and playlists you play will show up here.", "播放过的专辑和歌单会出现在这里。", "播放過的專輯和歌單會出現在這裡。"), NONE, NONE),
    MESSAGE(M_NO_OFTEN, L("Belum ada lagu di sini", "Nothing here yet", "这里还没有歌曲", "這裡還沒有歌曲"),
            L("Lagu yang kamu dengarkan minimal setengahnya akan muncul di sini.", "Songs you hear at least half of will show up here.", "听完一半以上的歌曲会出现在这里。", "聽完一半以上的歌曲會出現在這裡。"), NONE, NONE),
    MESSAGE(M_EMPTY_LIST, L("Playlist masih kosong", "This playlist is empty", "歌单是空的", "歌單是空的"),
            L("Isi dengan lagu yang kamu suka.", "Fill it with songs you like.", "添加你喜欢的歌曲吧。", "加入你喜歡的歌曲吧。"),
            L("Tambah lagu", "Add songs", "添加歌曲", "加入歌曲"), L("Hapus playlist", "Delete playlist", "删除歌单", "刪除歌單")),
    MESSAGE(M_DELETE, L("Hapus playlist ini?", "Delete this playlist?", "删除此歌单？", "刪除此歌單？"),
            L("Lagunya tetap ada di kartu.", "The songs stay on the card.", "歌曲仍会保留在卡中。", "歌曲仍會保留在卡中。"),
            L("Hapus", "Delete", "删除", "刪除"), CANCEL),
    MESSAGE(M_USB_OFF, L("USB Audio belum aktif", "USB Audio is off", "USB Audio 未开启", "USB Audio 未開啟"),
            L("Keluar, lalu di Disc pilih Settings, Working Mode, USB Audio. Setelah itu buka lagi Rimakata.", "Leave, then choose Settings, Working Mode, USB Audio on the Disc and open Rimakata again.",
              "请退出，在 Disc 的设置中把工作模式设为 USB Audio，然后重新打开 Rimakata。", "請離開，在 Disc 的設定中把工作模式設為 USB Audio，然後重新開啟 Rimakata。"), NONE, NONE),
    MESSAGE(M_USB_AGAIN, L("Instal ulang untuk USB", "Install again for USB", "请为 USB 重新安装", "請為 USB 重新安裝"),
            L("Keluar, buka Browse files, lalu ketuk app.json milik Rimakata sekali lagi.", "Leave, open Browse files and tap Rimakata's app.json once more.",
              "请退出，打开文件浏览器，再次点按 Rimakata 的 app.json。", "請離開，開啟檔案瀏覽器，再次點按 Rimakata 的 app.json。"), NONE, NONE),
    MESSAGE(M_USB_NONE, L("DAC USB belum terbaca", "USB DAC not found yet", "未检测到 USB DAC", "未偵測到 USB DAC"),
            L("Pilih mode USB DAC di alat itu. Masih belum? Keluar, putar lagu di player Disc sampai terdengar, lalu buka Rimakata lagi.",
              "Set the other device to USB DAC mode. Still nothing? Leave, play a song in the Disc's player until you hear it, then open Rimakata again.",
              "请将设备设为 USB DAC 模式。若仍无效，请退出，先用 Disc 播放器播放到有声音，再打开 Rimakata。", "請將裝置設為 USB DAC 模式。若仍無效，請離開，先用 Disc 播放器播放到有聲音，再開啟 Rimakata。"), NONE, CHARGE),
    MESSAGE(M_USB_CHARGE, L("Siap mengisi baterai", "Ready to charge", "可以充电了", "可以充電了"),
            L("Colokkan pengisi daya ke Disc.", "Plug a charger into the Disc.", "请给 Disc 接上充电器。", "請為 Disc 接上充電器。"), NONE, NONE),
    MESSAGE(M_USB_CHARGING, L("Baterai sedang diisi", "Charging", "正在充电", "正在充電"),
            L("Untuk memakai DAC lagi: cabut pengisi daya, keluar, putar dulu lewat player Disc, lalu buka Rimakata lagi.",
              "To use a DAC again: unplug the charger, leave, play a song in the Disc's player, then open Rimakata again.",
              "要再次使用 DAC：请拔下充电器并退出，先用 Disc 播放器播放，再打开 Rimakata。", "要再次使用 DAC：請拔下充電器並離開，先用 Disc 播放器播放，再開啟 Rimakata。"), NONE, NONE),
    MESSAGE(M_CHARGE_ASK, L("Isi baterai sekarang?", "Charge the battery now?", "现在充电？", "現在充電？"),
            L("DAC USB baru bisa dipakai lagi setelah Rimakata dibuka ulang.", "A USB DAC won't work again until you reopen Rimakata.", "重新打开 Rimakata 之前，将无法使用 USB DAC。", "重新開啟 Rimakata 之前，將無法使用 USB DAC。"), CHARGE, CANCEL),
    MESSAGE(M_USB_ON, L("DAC USB tersambung", "USB DAC connected", "USB DAC 已连接", "USB DAC 已連接"),
            L("%s\nUntuk suara utuh, kecilkan dulu volume DAC, lalu pakai volume 100 tanpa equalizer.", "%s\nFor unchanged sound, turn the DAC down first, then use volume 100 without equalizer.",
              "%s\n若要原样输出，请先调低 DAC 音量，再将音量设为 100 并关闭均衡器。", "%s\n若要原樣輸出，請先調低 DAC 音量，再將音量設為 100 並關閉等化器。"), NONE, NONE),
    MESSAGE(M_LOUD, L("Kecilkan dulu volume DAC", "Turn the DAC down first", "请先调低 DAC 音量", "請先調低 DAC 音量"),
            L("Rimakata tidak tahu volume DAC. Di atas 40, suaranya bisa terlalu keras untuk telinga.", "Rimakata can't see the DAC's volume. Above 40 it may be too loud for your ears.",
              "Rimakata 无法得知 DAC 的音量。超过 40 时，声音可能过大而伤耳。", "Rimakata 無法得知 DAC 的音量。超過 40 時，聲音可能過大而傷耳。"),
            L("Sudah, lanjut", "Done, go on", "已调低，继续", "已調低，繼續"), L("Tetap di 40", "Stay at 40", "保持 40", "保持 40")),
};

void text_set(language lang)
{
    current = lang;
}

void text_bytes(char *out, size_t size, uint64_t bytes)
{
    static const char *const units[] = {"MB", "GB", "TB"};
    uint64_t tenth = 100000;
    int unit = 0;
    while (unit < 2 && bytes >= tenth * 9995) { /* what would be rounded to 1000 is one of the next */
        tenth *= 1000;
        ++unit;
    }
    uint64_t whole = bytes / tenth, half = bytes % tenth * 2 >= tenth;
    whole += half;
    if (whole >= 1000) /* from a hundred on nobody needs the tenths */
        snprintf(out, size, "%llu %s", (unsigned long long)(bytes / (tenth * 10) + (bytes % (tenth * 10) >= tenth * 5)), units[unit]);
    else if (whole % 10)
        snprintf(out, size, "%d%c%d %s", (int)whole / 10, current == LANG_ID ? ',' : '.', (int)whole % 10, units[unit]);
    else
        snprintf(out, size, "%d %s", (int)whole / 10, units[unit]);
}

static const char *const months[][12] = {
    {"Januari", "Februari", "Maret", "April", "Mei", "Juni", "Juli", "Agustus", "September", "Oktober", "November", "Desember"},
    {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}};

void text_date(char *out, size_t size, const struct tm *day)
{
    static const char *const week[][7] = {{"Minggu", "Senin", "Selasa", "Rabu", "Kamis", "Jumat", "Sabtu"},
                                          {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"},
                                          {"日", "一", "二", "三", "四", "五", "六"}};
    if (current == LANG_ID || current == LANG_EN)
        snprintf(out, size, "%s, %d %s", week[current][day->tm_wday], day->tm_mday, months[current][day->tm_mon]);
    else
        snprintf(out, size, "%d月%d日 星期%s", day->tm_mon + 1, day->tm_mday, week[2][day->tm_wday]);
}

void text_month(char *out, size_t size, int month)
{
    if (!month)
        snprintf(out, size, "%s", text(T_MONTH_LATELY));
    else if (current == LANG_ID || current == LANG_EN)
        snprintf(out, size, "%s %d", months[current][month % 12], month / 12);
    else
        snprintf(out, size, "%d年%d月", month / 12, month % 12 + 1);
}

void text_span(char *out, size_t size, int seconds)
{
    char number[24];
    int minutes = seconds ? (seconds + 30) / 60 : 0, tenths = (seconds + 180) / 360;
    if (minutes < 60) {
        snprintf(out, size, text(T_NAP_MINUTES), seconds && !minutes ? 1 : minutes);
        return;
    }
    if (tenths < 100 && tenths % 10)
        snprintf(number, sizeof(number), "%d%c%d", tenths / 10, current == LANG_ID ? ',' : '.', tenths % 10);
    else
        snprintf(number, sizeof(number), "%d", tenths < 100 ? tenths / 10 : (seconds + 1800) / 3600);
    snprintf(out, size, text(T_HOURS), number);
}

language text_lang(void)
{
    return current;
}

const char *text(int id)
{
    const char *s = table[id][current];
    return s ? s : "";
}

int text_match(const char *tag)
{
    char t[24];
    size_t n = 0;
    for (; tag[n] && n + 1 < sizeof(t); ++n)
        t[n] = tag[n] == '_' ? '-' : (char)tolower((unsigned char)tag[n]);
    t[n] = '\0';
    if (!strncmp(t, "zh", 2) && (t[2] == '-' || !t[2]))
        return strstr(t, "hant") || strstr(t, "-tw") || strstr(t, "-hk") || strstr(t, "-mo") ? LANG_HANT : LANG_HANS;
    if (!strncmp(t, "en", 2) && (!isalpha((unsigned char)t[2]) || !strcmp(t, "english") || !strcmp(t, "eng")))
        return LANG_EN;
    if ((!strncmp(t, "id", 2) || !strncmp(t, "in", 2)) && (t[2] == '-' || (!t[2] && n == 2)))
        return LANG_ID;
    return -1;
}

int text_system(int number)
{
    /* The numbers the Disc uses. The languages Rimakata doesn't speak get English. */
    static const language numbers[] = {LANG_HANS, LANG_HANT, LANG_EN};
    return number >= 0 && number < 3 ? (int)numbers[number] : number >= 0 && number < 30 ? LANG_EN : -1;
}
