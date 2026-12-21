# Audit ulang GBADuo Android dan Linux · 18 Desember 2026

## Shelf, Companion Pack Browser dan dialog Linux

[Laporan perbandingan Android dan Linux](build/dialogs-visual/index.html) mencakup 104 pasangan gambar. Filter **Aplikasi** menampilkan 29 perbandingan. Sebanyak 28 lolos ambang ketat pada 960 × 540. Batasnya 0,2% piksel dengan selisih di atas 40 pada salah satu kanal RGB. Tidak ada pasangan aplikasi yang identik per piksel.

| Tampilan | Selisih piksel di atas 40 |
|---|---:|
| Shelf | 0,1599% |
| List | 0,1384% |
| Katalog | 0,0961% |
| Browser setelah status dimuat | 0,1617% |
| Browser dengan acuan lama | 0,3534% |
| Quick Menu, Save state, Load state | 0,0000% masing-masing |
| Halaman Achievements | 0,0615% |
| Dialog Achievements | 0,1564% |
| Popup Achievements | 0,0866% |
| Konfirmasi keluar | 0,1551% |

Acuan Browser lama diambil sebelum Android memperbarui status tombol **No pack**. Pengujian tambahan memanggil `showStatus` dan `showNoPack`, lalu memeriksa tombol aktif dan berukuran positif. Kedua acuan dibandingkan dengan gambar Linux yang sama. [Tujuh perbandingan menu dan achievement](build/dialogs-comparison/index.html) juga memuat metrik dengan ambang kanal 24.

Pengujian lokal lulus 7/7 dan Debian ARM64 lulus 6/6. Pengujian integrasi offline mengindeks 108 game dan menjalankan Apotris, Final Fantasy VI Advance dan Pokémon FireRed selama 180 frame per pack. Ketiganya berhasil menyimpan ke slot 2 melalui Quick Menu, menyalin state dan membatalkan penghapusan pack sebelum penghapusan dari direktori sementara. Enam pengujian penolakan izin tulis berhasil pada kombinasi ROM dan pack Minish Cap serta Pokémon Unbound.

Panel tangkapan Linux pada laporan memuat 24 gambar tanpa pembanding Android. Cakupan ini belum membuktikan kesamaan seluruh dialog, semua resolusi, atau navigasi pada handheld fisik. Di luar aplikasi, 14 tampilan pack dengan ROM dan lima contoh widget masih di atas ambang ketat. Kelima layout tanpa ROM lolos. [Semua temuan tersisa](build/dialogs-visual/remaining.tsv) tetap dicatat.

## Pengujian ulang 37 temuan visual

Sebanyak 16 dari 37 kasus kini lolos. [Laporan visual sebelumnya](build/fractional-visual/index.html) memuat 96 perbandingan dan [daftar 21 kasus tersisa](build/fractional-visual/remaining.tsv) memuat 14 pack dengan ROM dan tujuh kasus UI atau contoh proyek. Semua kasus memenuhi ambang rata-rata RGB 4/255. Empat gambar identik. Batas ketat tetap 0,2% piksel dengan selisih lebih dari 40 pada salah satu kanal RGB.

| Kelompok | Kasus | Lolos sebelumnya | Lolos sekarang |
|---|---:|---:|---:|
| Pack dengan ROM | 65 | 37 | 51 |
| Layout dengan data kosong | 5 | 4 | 5 |
| UI dan contoh proyek | 26 | 18 | 19 |
| Total | 96 | 59 | 75 |

Dari 95 acuan Android yang sama, tidak ada yang berubah dari lolos menjadi gagal. Acuan Shin Megami Tensei II berubah dan masih gagal. Dua kasus yang sudah gagal menunjukkan sedikit kenaikan selisih piksel, yaitu Mega Man Battle Network 2 dari 0,9806% ke 1,0064% dan Party CSS Detail dari 1,7427% ke 1,7519%.

Linux kini menghitung posisi absolut dari tepi kanan dan bawah sebelum pembulatan, memperhitungkan tinggi minimum flex saat meratakan isi, dan menerapkan opasitas kelompok setelah menggambar anak. Rasterisasi font dan bayangan mempertahankan ukuran pecahan. Bingkai, label kartrid, garis luar logo dan penghitung library memakai geometri yang lebih presisi. Selisih list turun dari 2,6541% ke 0,1384%. Shelf turun dari 2,7232% ke 1,3596%.

[Replay ARM64](build/debian-arm64/fractional/replay/matrix.tsv) menjalankan 65 pack dengan ROM asli, termasuk 13 kasus dengan salinan save. [Lima layout](build/debian-arm64/fractional/layouts/matrix.tsv) menggunakan data kosong. Robolectric merender snapshot Linux yang sama untuk dibandingkan pada 538 × 468. UI menggunakan referensi Android dari proyek. [Enam tes Debian ARM64](build/debian-arm64/fractional/verify.log), [tujuh tes host](build/bench/u7log) dan [29 tes Android terpilih](build/debian-arm64/fractional/android.log) lulus. Pengujian belum mencakup handheld fisik atau sesi gameplay Android independen.

## Pengujian ulang 68 temuan visual

Dari 95 kasus awal, 58 kini lolos ambang ketat, naik dari 27. Sebanyak 31 dari 68 temuan awal sudah lolos. [Daftar 37 kasus tersisa](build/tile-visual/remaining.tsv) mencakup 28 pack dengan ROM, delapan layar UI dan contoh proyek, serta satu layout tanpa ROM yang cocok. [Laporan visual](build/tile-visual/index.html) menyediakan gambar Android, Linux, selisih piksel, dan gambar Linux sebelumnya bila acuan Android sama.

| Kelompok awal | Kasus | Lolos sebelumnya | Lolos sekarang | Identik sekarang |
|---|---:|---:|---:|---:|
| Pack dengan ROM | 65 | 22 | 37 | 2 |
| Layout tanpa ROM yang cocok | 4 | 3 | 3 | 1 |
| UI dan contoh proyek | 26 | 2 | 18 | 0 |

Pada 92 pasangan dengan acuan Android identik, 31 berubah dari gagal menjadi lolos dan tidak ada perubahan dari lolos menjadi gagal. Acuan untuk Legacy of Goku, Buu’s Fury, dan Pokémon Unbound Simple berubah saat pack lokal diperbarui. Ketiganya tetap memiliki status yang sama dengan audit awal. Satu layout tambahan Pokémon Light Platinum Simple identik dengan Android untuk data kosong. Dengan tambahan tersebut, 59 dari 96 lolos ketat, empat identik, dan seluruhnya memenuhi ambang rata-rata RGB 4/255. Ambang ketat tetap membatasi piksel dengan selisih lebih dari 40 di salah satu kanal RGB hingga 0,2%.

Linux memperhitungkan jarak antarglif, tinggi alami baris pertama dan terakhir, posisi gambar, serta batas ubin latar pecahan. Interpolasi gambar memperhitungkan alfa agar sisi transparan tidak menghitam. Editor kontrol dan tampilan saat bermain menggunakan bentuk serta label tombol yang sama. Selisih Mother 3 turun dari 0,5981% ke 0,0683%. List, shelf, dan Legacy of Goku masih melebihi 2,6%.

[Replay Linux ARM64](build/debian-arm64/tile/replay/matrix.tsv) memakai 65 pack dan ROM asli. Harvest Moon More Friends of Mineral Town melewati batas waktu Lua saat probe paralel dan berhasil saat dijalankan sendiri tanpa perubahan batas waktu. [Lima layout](build/debian-arm64/tile/layouts/matrix.tsv) diuji dengan data kosong. Android Robolectric SDK 34 merender snapshot Linux yang sama pada 538 × 468. Uji ini belum membandingkan eksekusi Lua Android secara independen atau perangkat handheld fisik.

## Tindak lanjut P2

| Bagian | Implementasi Linux dan batas uji |
|---|---|
| Gambar game | GLES memakai sumber shader Android untuk prescale, sampling berdasarkan luas piksel, Ambient dan dua tahap tilt-shift. Grid LCD dan preset libretro tetap memakai resolusi layar. Tanpa EGL, filter CPU masih berupa pendekatan. |
| Ambient | Linux membaca `ambient()` setiap 15 frame, mempertahankan nilai valid saat Lua mengalami galat, dan memakai `layers.c` untuk kedalaman GBA serta pergerakan latar. Tes memeriksa 60 frame per ROM pada Sword of Mana EU/US dan Summon Night. Probe dinyalakan langsung dalam tes karena pack dapat menonaktifkan efek di layar judul. |
| Library | Drag, fling, snap serta animasi pilihan memakai posisi pecahan. Favorit dan 20 game terakhir memakai nama file lengkap dengan ekstensi, termasuk saat membaca path lama. Pilihan folder tetap memakai path. Save tetap berdasarkan CRC. |
| Browser | Saat reload, ikon berputar setiap 900 ms dan indikator berubah opasitas tiap 600 ms. Navigasi detail dihaluskan, termasuk saat memakai layar kedua. |
| Teks | Overlay FPS/CPU dan notifikasi memakai Plex Mono Semibold. Pesan pack dibungkus mengikuti lebar layar. Browser, Quick Menu, dialog izin dan pesan slot memiliki teks Spanyol. Waktu mengikuti locale sistem bila tersedia dan ada format cadangan Inggris/Spanyol. |
| Layout | Flex mempertahankan pecahan margin hingga penempatan akhir. Batas ukuran setiap anak diperhitungkan saat membagikan kembali ruang kepada saudara lain. |

[Matriks ROM](build/debian-arm64/p2new/audit/matrix.tsv) memuat 227 percobaan. Seluruh 102 peluncuran dasar dan 119 pasangan yang didukung lulus. Lima pasangan ditolak karena ROM atau revisi tidak didukung dan satu pack FireRed menolak ROM modifikasi. [Replay](build/debian-arm64/p2new/replay/matrix.tsv) mencakup 65 pack dengan ROM. [Empat layout](build/debian-arm64/p2new/layouts/matrix.tsv) tanpa ROM yang cocok diuji dengan data kosong.

[Perbandingan visual](build/p2final-visual/index.html) pada snapshot yang sama memakai Robolectric SDK 34 untuk panel Android dan SDL Debian ARM64 untuk panel Linux. Referensi UI berasal dari proyek. Untuk kanvas yang diperbesar setidaknya 2×, Linux menata konten pada ukuran desain lalu mentransformasikan gambar, clip, dan target sentuh bersama. Di bawah 2×, Linux mempertahankan rasterisasi font pada resolusi tampilan. Nilai rata-rata selisih RGB Legacy of Goku turun dari 11,49 ke 3,91 dan Buu’s Fury dari 8,20 ke 0,51.

| Kelompok | Jumlah | Selisih rata-rata ≤ 4/255 | Ambang ketat | Identik |
|---|---:|---:|---:|---:|
| Pack dengan ROM | 65 | 65 | 22 | 2 |
| Layout tanpa ROM yang cocok | 4 | 4 | 3 | 1 |
| UI dan contoh proyek | 26 | 26 | 2 | 0 |

Ambang ketat memperbolehkan paling banyak 0,2% piksel dengan selisih lebih dari 40 pada satu kanal. Masih terlihat selisih rasterisasi teks dan posisi elemen, khususnya pada Legacy of Goku, Mega Man Battle Network 2 dan Fire Emblem The Sacred Stones. Tes ini menggunakan snapshot emulator Linux untuk kedua renderer. Eksekusi Lua Android belum dibandingkan secara independen.

[Tes Android terpilih](build/debian-arm64/p2new/isolated.log) lulus 29/29 di direktori build terpisah untuk PackAuditTest, AchievementAuditTest, ScreenFitTest, TiltShiftTest dan LibraryFilterTest. [CTest Debian ARM64](build/debian-arm64/p2new/fit.log) dan [CTest lokal](build/p2fit.log) lulus 6/6 dan 7/7. [Tes integrasi](build/debian-arm64/p2new/verified.log) meliputi launcher, pengelolaan pack lokal, Quick Menu, sinkronisasi slot, izin tulis dan render GLES dengan frame asli serta parameter cahaya uji. [Uji display](build/debian-arm64/display-p2.log) memakai simulasi hotplug.

Perbedaan penyedia dokumen, URI, APK dan AppImage mengikuti platform masing-masing. Migrasi mempertahankan sumber lama. Pengujian ini tidak mengukur performa GPU handheld fisik atau membuktikan semua interaksi identik pada setiap ukuran layar.

## Tindak lanjut P0 dan P1

Perubahan berikut sudah diterapkan di Linux. Uraian temuan di bawah bagian ini adalah catatan sebelum perbaikan.

| Temuan | Perilaku sesudah perbaikan |
|---|---|
| Konflik save | Sinkronisasi keluar mempertahankan sesi lokal ketika kedua sisi berubah, memverifikasi cadangan konflik dan memberi tahu pemain. Perubahan eksternal saja diambil saat masuk berikutnya. |
| Autosave | Tetap lokal. File auto lama di mirror dibiarkan utuh, termasuk ketika mengimpor save. |
| Izin Lua | Hook frame meminta keputusan pada frame pertama jika deklarasi pack dan pengaturan global mengizinkannya. Penolakan bertahan dan tidak membuka akses tulis. |
| Shader | Off per game mengikuti default global saat peluncuran. Baris Default menampilkan nama pilihan global. Pilihan lama tetap dapat dibaca. |
| Slot dan pemulihan | Pembatalan pemilih slot melanjutkan game. Pemilihan manual tidak mengganti slot hotkey. Pemulihan sebelum perubahan pack mempertahankan runtime dan cadangan asli. Hook yang sudah diizinkan dapat berjalan lagi. |
| Hotkey dan keluar | Modifier ditahan sampai keputusan tap atau kombinasi. Tap tunggal dikirim tiga frame. Kombinasi tidak bocor ketika modifier dilepas lebih dulu. Dialog keluar memilih Keep playing pada awalnya. |
| Launcher dan layar | Peluncuran langsung memakai jalur kartu dan statistik yang sama dengan library. Perubahan display dan status foreground ditangani di player. |

**Bukti uji.** [Probe FireRed](build/debian-arm64/probe-fixed.log) menunjukkan `resolved=1`, `Resume=1`, `auto copied=0`, sesi aktif tetap `session` setelah peluncuran berikut dan cadangan berisi `external`. [Enam probe izin](build/debian-arm64/consent-fixed.log) menghasilkan `prompt=1 allowed=0`. [Simulasi monitor](build/debian-arm64/display-live.log) menjalankan FireRed dalam tiga mode. [Matriks baru](build/debian-arm64/p01-fixed/audit/matrix.tsv) menjalankan 102 ROM tanpa pack dan 122 percobaan dengan pack. Sebanyak 116 percobaan berhasil untuk 63 pack berbeda, termasuk 12 dengan salinan save. Enam pasangan yang tidak cocok tetap ditolak sesuai pemeriksaan kompatibilitas.

[Log Debian ARM64](build/debian-arm64/p01-fixed/final.log) · [Log lokal](build/fixes.log) · [Tes Android terpilih](build/fix-gradle.log) · [Pembanding visual](build/fixes-visual/index.html). Dialog keluar Android diambil dari AlertDialog dengan resource dan konfigurasi HotkeyActions di Robolectric SDK 34. Tes tidak mengoperasikan akun daring, monitor atau kontroler fisik. Semua data uji tulis berada di folder sementara. Perbedaan font dan rasterisasi tetap terlihat.

## Catatan audit sebelum perbaikan

Cabang `linux`, sesudah implementasi P2. Audit ini menilai sumber di workspace termasuk perubahan yang belum masuk Git. Prioritas di bawah adalah rekomendasi baru berdasarkan dampak. Tabel lama di [arsip audit](AUDIT_ANDROID_LINUX.md) merekam keadaan sebelumnya.

**Kesimpulan.** Linux sudah memiliki alur utama library, settings, pemutar, katalog, runtime pack dan RetroAchievements. Perbedaan paling berdampak ada pada pilihan pemenang konflik save, izin skrip per frame, dan input yang lolos ke game. Belum ada bukti kehilangan permanen save dalam tes ini. Tidak ada perubahan kode aplikasi dalam audit ini.

## P0 · Lindungi progres permainan

**Konflik save saat keluar.** Uji memakai identitas FireRed `7845fbdd` dan isi file penanda di dua folder sementara. Setelah sinkronisasi awal, kedua sisi diubah dan waktu modifikasi eksternal dibuat empat detik lebih baru. Linux melaporkan sukses saat keluar, tetapi sisi eksternal tetap berisi `external`. Saat sinkronisasi dua arah berikutnya, file lokal berubah menjadi `external`. Isi sesi `session` ditemukan di file konflik. Android memilih sesi lokal untuk arah OUT dan mengarsipkan salinan lawan. Pemain Linux dapat melihat progres mundur tanpa peringatan setelah membuka ulang game. Prioritaskan aturan OUT, backup terverifikasi dan pesan konflik. [Android](../app/src/main/java/com/khumam/gbaduo/storage/SaveSync.kt#L135) · [Linux](src/sync.cpp#L154) · [hasil uji](build/debian-arm64/recheck/probe.log).

**Autosave ikut tersinkron.** Android menyelaraskan `game.sav`, `states/slotN.ss` dan `pack.json`. Linux juga menyalin `<crc>.auto` ke root mirror. Ini terkonfirmasi dalam tes yang sama. Kombinasi auto-load dan salinan lama lintas perangkat perlu diuji sebelum mengubah perilaku. Jangan menghapus file pengguna untuk menyamakan format. [Android](../app/src/main/java/com/khumam/gbaduo/storage/SaveSync.kt#L310) · [Linux](src/sync.cpp#L143).

## P1 · Perilaku yang dapat direproduksi

| Area | Temuan dan dampak | Bukti |
|---|---|---|
| Izin `game.lua` | Android meminta keputusan pertama ketika hook `frame()` aktif dan akses berstatus ASK. Linux meminta saat aksi tertentu saja. Untuk enam kombinasi Minish Cap EU/US dan Pokémon Unbound, versi biasa dan Simple, hook terdeteksi dan pengaturan global aktif tetapi tidak ada prompt selama 360 frame. Akses tetap ditolak. Tidak ada izin pack yang diberikan. | [Android](../app/src/main/java/com/khumam/gbaduo/emu/EmuThread.kt#L580) · [Linux](src/pack_runtime.cpp#L452) · [log](build/debian-arm64/recheck/consent.log) |
| Shader per game | Default global LCD Grid, game Off. Android kembali ke default. Linux menghasilkan shader 0 dan menyediakan pilihan terpisah Default dan Off. Perbedaan juga bertahan setelah pilihan melalui Quick Menu. | [Android](../app/src/main/java/com/khumam/gbaduo/emu/ShaderSettings.kt#L23) · [Linux](src/preferences.cpp#L80) · [uji](build/debian-arm64/recheck/probe.log) |
| B di pemilih slot | Android menutup pemilih dan melanjutkan game. Linux kembali ke menu utama, sehingga perlu satu kali B lagi. Daftar achievement memang seharusnya kembali ke menu. | [Android](../app/src/main/java/com/khumam/gbaduo/player/QuickMenu.kt#L137) · [Linux](src/quick.cpp#L132) · [uji](build/debian-arm64/recheck/probe.log) |
| Launcher eksternal | FireRed diluncurkan langsung selama 100 frame. Save dan metadata game terbentuk, riwayat dan durasi tidak terbentuk. Android mencatat Recent di player. Linux hanya mencatat sesudah kembali ke library. Jalur langsung juga melewati pembuatan kartu pendamping untuk game tanpa pack. | [Android](../app/src/main/java/com/khumam/gbaduo/player/PlayerActivity.kt#L138) · [Linux](src/main.c#L107) · [library](src/library.cpp#L266) · [log](build/debian-arm64/recheck/direct.log) |

## P1 · Perbedaan dari penelusuran kode

| Area | Android dan Linux | Bukti |
|---|---|---|
| Modifier hotkey | Android menahan input modifier, mengirim tiga frame saat dilepas sendiri dan menyerap tombol kombinasi sampai dilepas. Linux membaca status tiap frame dan hanya menekan input untuk chord aktif yang cocok. Modifier yang juga tombol game dapat masuk sebelum kombinasi lengkap atau sesudah salah satu tombol dilepas. | [InputMapper](../app/src/main/java/com/khumam/gbaduo/emu/InputMapper.kt#L53) · [player](src/player.c#L425) |
| Keluar | Android menampilkan dialog untuk hotkey Exit. Linux langsung keluar pada `edge & 8`. Ada jalur Escape, Guide dan Start + Back yang juga keluar. Auto save default mati. | [HotkeyActions](../app/src/main/java/com/khumam/gbaduo/player/HotkeyActions.kt#L75) · [player](src/player.c#L486) |
| Slot aktif | Android mengubah slot hotkey ketika pengguna memilih Next/Previous. Linux juga mengubah slot hotkey setelah save/load manual melalui menu, lalu menyimpannya ketika keluar. Dampaknya quick save berikutnya bisa menuju slot lain. | [Android](../app/src/main/java/com/khumam/gbaduo/player/HotkeyActions.kt#L69) · [Linux](src/player.c#L365) |
| Pemulihan sebelum perubahan pack | Sesudah load slot khusus, Linux menghentikan runtime pack dan menutup layar sekundernya. Jalur load Android tidak menghentikan pack. Menjaga pemulihan agar tidak langsung ditimpa ulang perlu dipertimbangkan saat menyamakan perilaku. | [Android](../app/src/main/java/com/khumam/gbaduo/emu/EmuThread.kt#L639) · [Linux](src/player.c#L372) |
| Layar kedua | Android mengatur tampilan terpisah saat player berpindah latar. Linux menangani tambah/lepas display di library, sedangkan player membuat jendela saat mulai dan menangani penutupannya. Display baru selama game belum otomatis mendapat companion. | [Android](../app/src/main/java/com/khumam/gbaduo/player/PlayerActivity.kt#L609) · [library](src/library.cpp#L138) · [player](src/player.c#L252) |

## P2 · Tampilan dan interaksi

- **Ambient dan gambar game.** Android menggunakan peta kedalaman layer, pencahayaan dan bayangan, serta prescale bilangan bulat sebelum pengecilan pada kondisi tertentu. Linux menggunakan grade warna CPU, arah sinar dan vignette. `layers.c` tidak ditautkan ke runtime Linux. Jalur gambar biasa memakai nearest dan tilt-shift CPU. Ini tidak tercakup dalam perbandingan panel pack. [GameView](../app/src/main/java/com/khumam/gbaduo/emu/GameView.kt#L610) · [runtime](src/pack_runtime.cpp#L509) · [picture](src/picture.cpp#L56) · [build](CMakeLists.txt#L63).
- **Library dan browser.** Android memakai scroll kontinu, fling, snap dan animasi posisi. Di library Linux satu gestur menghasilkan satu langkah setelah dilepas. Browser Linux sudah memiliki katalog, detail, pratinjau, unduh, update dan hapus. Animasi ikon reload dan indikator status Android belum setara. [Carousel](../app/src/main/java/com/khumam/gbaduo/library/ui/CartridgeCarousel.kt#L63) · [gesture](src/view.cpp#L778) · [browser Android](../app/src/main/java/com/khumam/gbaduo/companion/ui/CompanionShelfActivity.kt#L395) · [browser Linux](src/pack_view.cpp#L49).
- **Bahasa dan pesan.** Sisa string bahasa Inggris ada di Quick Menu, slot, browser dan dialog izin. Waktu slot memakai format tetap. FPS, CPU dan pesan player masih memakai SDL debug text. Galat awal pack dipotong ke 26 byte, termasuk ketika Hardcore memblokir pack. [Quick Menu](src/quick.cpp#L49) · [browser](src/pack_view.cpp#L24) · [izin](src/pack_layout.cpp#L1480) · [overlay](src/picture.cpp#L172) · [galat](src/player.c#L248).
- **Identitas library.** Android menyimpan favorit dan Recent berdasarkan nama file. Linux memakai path. Perpindahan lokasi dan dua game dengan nama sama menghasilkan perilaku berbeda. [GameMarks](../app/src/main/java/com/khumam/gbaduo/library/GameMarks.kt#L8) · [shelf](src/shelf.cpp#L286).
- **Perbedaan platform.** Linux memakai path, URI file lokal dan pembaruan AppImage sesuai paket. Android memakai penyedia dokumen, intent dan APK. Migrasi Linux menyalin data lama sambil mempertahankan sumber. Paritas hasil pengguna perlu dipisahkan dari mekanisme OS.

## Pengujian ulang dan batas cakupan

- [Inventaris](build/recheck-visual/sources.tsv) mencakup 179 file Kotlin, 23 file native/build Android, 27 XML resource dan 59 file sumber Linux. Inventaris dihitung otomatis. Penelusuran manual berfokus pada alur fitur dan cabang yang berbeda. Dependensi pihak ketiga tidak diaudit internal.
- [Debian ARM64](build/debian-arm64/recheck/run.log) lulus 6/6 CTest. Indeks hangat mendeteksi 100 game. Pengujian player terpisah lulus untuk Apotris, FFVI Advance dan FireRed termasuk launcher, perpindahan ROM, migrasi dan save slot 2 ke mirror.
- [Matriks mGBA](build/debian-arm64/recheck/audit/matrix.tsv) memakai ROM dan pack asli dari checkout hanya-baca. 100/100 ROM berjalan dalam pengujian awal. Dari 122 kombinasi ada 116 yang berjalan termasuk 12 dengan salinan save. Enam ditolak oleh pemeriksaan versi atau probe, yaitu empat Unbound di FireRed, satu Light Platinum di Ruby dan satu FireRed Simple di Unbound. Tidak ditemukan crash di matriks ini.
- [Cakupan](build/recheck-visual/coverage.tsv) memuat 67 pack lokal dan 66 entri katalog. Sebanyak 65 ID sama. `wario-land-4-companion` hanya ada di katalog. Shin Megami Tensei II dan Unbound Simple hanya ada di lokal. Empat pack lokal diuji layout kosong karena ROM yang cocok tidak tersedia, yaitu Lady Sia, Star Wars Episode III, Super Mario Land 2, dan Wario Land 4 versi Koyote. Parser Android menerima semua manifest dengan satu peringatan CSS pada Wario versi Koyote.
- [Replay](build/debian-arm64/recheck/replay/matrix.tsv) memilih satu kasus per pack yang berhasil pada 538 × 468, memakai state UI dan sprite yang sama untuk SDL dan Compose Robolectric SDK 34. Ada 46 aksi openEarly, 47 snapshot ready dan 16 belum ready. Tidak ada sprite gfx yang diminta tetapi hilang. Hasil ini menguji render pada satu titik, belum membandingkan eksekusi Lua Android secara independen.
- [Android](build/debian-arm64/recheck/android.log) lulus 729 dari 734 tes termasuk fixture audit. [Uji ulang dua kelas](build/debian-arm64/recheck/androidreplay.log) mengulang lima kegagalan. Empat timeout Compose saat capture pada PackScreenshotTest dan satu NPE saat membuat ImageBitmap pada CompanionTreeTest. Ini membatasi verifikasi screenshot contoh. Belum ada bukti bahwa kelima kegagalan tersebut berasal dari Linux.

### Hasil visual

[Galeri Android dan Linux](build/recheck-visual/index.html) · [Data per layar](build/recheck-visual/visual.tsv) · [Prosedur](tests/audit/README.md)

| Kelompok | Jumlah | Selisih rata-rata RGB ≤ 4/255 | Lulus ketat | Identik |
|---|---:|---:|---:|---:|
| Pack dengan ROM | 63 | 63 | 20 | 2 |
| Layout kosong | 4 | 4 | 3 | 1 |
| UI dan contoh referensi proyek | 26 | 26 | 2 | 0 |
| Total | 93 | 93 | 25 | 3 |

Ambang ketat memperbolehkan maksimal 0,2% piksel dengan selisih lebih dari 40 di salah satu kanal. Seluruh layar masuk perhitungan termasuk latar. Selisih rata-rata terbesar pada pack adalah Mega Man Battle Network 2 (3,603), Fire Emblem The Sacred Stones (3,457) dan Castlevania Aria of Sorrow (3,123). Pada Mega Man terlihat pergeseran teks baris chip dan satu baris terpotong di batas bawah. Pada UI, periksa About, Shelf, RetroAchievements dan List terlebih dulu. Referensi UI berasal dari file proyek. Belum semua submenu atau ukuran layar punya gambar pembanding.

Tes dilakukan offline dengan SDL virtual. Layanan akun, unduhan dan update nyata, perilaku layar ganda fisik, latensi audio, kontroler fisik, kondisi baterai, gameplay panjang, serta penulisan RAM yang disetujui belum diverifikasi. Log dan galeri bersifat lokal di direktori build dan dapat berisi nama ROM atau aset game.
