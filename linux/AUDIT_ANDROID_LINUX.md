# Audit GBADuo Android dan Linux

**[Audit ulang sesudah P2](AUDIT_RECHECK.md)** memuat hasil terbaru, termasuk pengujian konflik save, izin frame Lua dan 93 pasangan gambar. Bagian di bawah merekam pengujian tahap sebelumnya.

## Implementasi P2 · 18 Desember 2026

- **Achievement Details** menampilkan daftar per akun, poin, progres, dan tujuan yang sudah dibuka lebih dulu di Game Settings. Quick Menu memakai urutan runtime dan memperbarui data saat menu dibuka.
- **Achievement Popups** menampilkan antrean notifikasi dengan badge, poin, ringkasan game, pesan galat, putus koneksi, dan koneksi pulih. Uji offline memeriksa pergantian popup, waktu tampil dan badge yang terlambat dimuat.
- **Legacy Migration** mengimpor save, state dan pilihan pack dari struktur data Android lama. Linux mempertahankan sumber, melewati tujuan yang sudah ada dan mencatat hasil migrasi agar pack yang dilepas tidak dipasang kembali. Izin menulis data game tidak dipindahkan.
- **External Launcher** menerima path lokal dan URI `file://`. Peluncuran kedua dengan pengguna dan direktori save sama mengirim ROM ke proses Linux yang sedang berjalan. Gunakan path hasil mount untuk penyedia dokumen Android.

### Perbandingan visual P2

[Perbandingan gambar](build/p2-comparison/index.html) menggunakan tampilan Android dari Robolectric SDK 34 dan SDL Debian ARM64, ukuran 960 × 540. Kedua sisi memakai data achievement offline yang sama. Selisih dihitung untuk seluruh frame termasuk latar.

| Tampilan | Rata-rata selisih absolut RGB dari 255 | Piksel dengan selisih kanal maksimum di atas 24 |
| --- | ---: | ---: |
| Game Settings → Achievements | 0,770 | 0,894% |
| Quick Menu → Achievements | 0,593 | 0,771% |
| Popup tanpa badge | 0,087 | 0,106% |

Masih ada perbedaan rasterisasi huruf, tanda centang dan spasi. Uji menggunakan input simulasi dan driver SDL virtual. Belum ada verifikasi akun RetroAchievements online atau handheld fisik. Lihat [prosedur pengujian](tests/audit/README.md).

### Uji integrasi P2

[Log lokal](build/p2.log) dan [log Debian ARM64](build/debian-arm64/p2-final.log) mencakup Apotris, Final Fantasy VI Advance dan Pokémon FireRed dengan pack masing-masing dari `gbaduo-companions`. Pengujian membuat state dari ROM asli di folder sementara dan menyusunnya sebagai data lama. Pengujian memeriksa isi slot 1, slot 9, autosave dan state sebelum penulisan pack, menjaga slot 2 yang sudah ada dan memeriksa pelepasan pack setelah migrasi. Tes proses Linux memeriksa pergantian FireRed ke Final Fantasy VI serta penyimpanan otomatis kedua game.

## Implementasi P0 dan P1 · 18 Desember 2026

- RetroAchievements kini memeriksa izin pause dari rcheevos dan mereset progres runtime setelah load state berhasil atau rewind dilepas. Uji offline dengan game simulasi memeriksa jeda 20 frame pertama, pause berulang, softcore dan reset.
- Sinkronisasi save memakai satu thread per sesi. Pengujian memeriksa perubahan SRAM pada frame ke-180, penggabungan permintaan, satu peringatan saat folder terputus dan penyalinan akhir.
- Library menyimpan header, CRC32 dan hasil arsip kosong di `rom-index-v1`. Pemindaian ulang menemukan 100 game tanpa menulis ulang indeks. Tes file sementara memeriksa invalidasi CRC saat waktu modifikasi berubah dengan ukuran tetap.
- Pengendali audio SDL menargetkan 50 ms atau minimum perangkat dan mengoreksi laju hingga 0,5%. Tes logika mencakup batas laju, jeda dua detik antar kenaikan target dan batas kapasitas.
- Kamus umum dan kamus per pack Android disertakan dalam instalasi Linux. Uji memeriksa teks statis, judul tab dan placeholder serta memastikan argumen aksi dan binding tetap utuh.

[Log lokal](build/p0.log) memuat 7 tes lulus dan [log Debian ARM64](build/debian-arm64/p0-final.log) memuat 6 tes lulus. Pada kedua build, `pack_live` menjalankan Apotris (55ae4312), Final Fantasy VI Advance (d708f5ab) dan Pokémon FireRed (7845fbdd) dengan pack asli. Setiap kasus menjalankan 180 frame di runtime pack dan 185 frame di player. Tes membandingkan CRC slot 2 dengan salinan di folder sinkronisasi dan memeriksa terjemahan Spanyol di layout.

Batas verifikasi meliputi output audio SDL virtual, RetroAchievements offline dan folder sinkronisasi sementara. Pengujian ini belum mengukur latensi speaker handheld, memakai akun online atau membandingkan kedua platform secara langsung.

## Hasil setelah perbaikan renderer Linux · 18 Desember 2026

[Laporan visual terbaru, 93 pasang gambar](build/parity/index.html) · [Angka per kasus](build/parity/visual.tsv) · [Matriks ROM](build/debian-arm64/final/audit/matrix.tsv) · [Cara mengulang](tests/audit/README.md)

- Parser pack memakai batas eksplisit 64 tingkat dengan pesan kesalahan json-c. The Minish Cap v3.3.6 kini lolos untuk BZMP dan BZME. Dari 222 percobaan ARM64, 100 file ROM berhasil dijalankan dan 116 dari 122 percobaan pack berhasil. Enam sisanya ditolak pemeriksaan kecocokan seperti sebelumnya.
- Setelah perubahan font terakhir, pengujian mengulang satu kasus per pack yang berhasil dan merender ulang pembanding Android dari snapshot masing-masing. Semua 63 tampilan dengan ROM lolos ambang rata-rata RGB 4/255. Sebanyak 20 lolos ambang ketat dan 2 identik secara piksel. Dari 62 gambar acuan yang dapat dibandingkan langsung dengan audit awal, 61 membaik dan satu tetap identik. Rata-rata galat turun dari 20,54 ke 1,12.
- Empat layout lokal lainnya diuji dengan data kosong tanpa Lua karena ROM yang sesuai tidak tersedia. Semua lolos ambang rata-rata, tiga lolos ambang ketat. ID katalog `wario-land-4-companion` tetap tidak tersedia secara lokal. Pack Koyote Wario memiliki ID berbeda.
- Pengujian satu keadaan pada 538×468 belum memastikan seluruh halaman, animasi dan interaksi sama. Sebanyak 47 snapshot menunjukkan `ready=true`, 16 masih menunggu. Layar The Minish Cap yang dibandingkan baru menampilkan latar. Tidak ada perbandingan emulasi independen pada perangkat Android.
- Seluruh 26 referensi UI tetap lolos ambang rata-rata. Tiga contoh Party CSS mengalami kenaikan galat dari 1,76 ke 2,08, 1,55 ke 1,60 dan 0,78 ke 0,85. Fixture widget membaik dari 2,49 ke 2,32. CTest host 6/6, Debian ARM64 5/5 dan uji Android Robolectric berhasil.

## Arsip audit awal sebelum perubahan

Bagian berikut mencatat temuan awal. Untuk status parser dan renderer setelah perbaikan, gunakan hasil di atas.

18 Desember 2026 · branch `linux` · HEAD `f246b5b` beserta perubahan lokal · sumber companion lokal `fad731b` beserta file lokal. HEAD saja tidak mewakili isi workspace. Kode aplikasi tidak diubah dalam audit.

**Belum 1:1.** Seluruh 26 halaman referensi lolos toleransi rata-rata proyek, tetapi 43 dari 62 tampilan pack dari ROM asli melampauinya. Dua ROM gagal memuat pack The Minish Cap. Perbedaan fungsi paling penting muncul pada rewind, Quick Menu, siklus pause, dan sinkronisasi save.

[Buka 88 pasang gambar dan selisihnya](build/audit/index.html) · [Hasil visual](build/audit/visual.tsv) · [222 percobaan](build/debian-arm64/audit/matrix.tsv) · [Cakupan pack](build/audit/coverage.tsv) · [Inventaris sumber dan SHA-256](build/audit/sources.tsv)

## Apa yang diuji

- Inventaris 179 berkas Kotlin, 23 berkas native dan build Android, 27 XML resource dan 49 berkas Linux. Pemeriksaan statis mengikuti jalur fitur dari UI sampai penyimpanan dan runtime. Inventaris tidak mengukur cakupan cabang. Dependensi vendor, kernel, driver dan seluruh baris mGBA tidak diaudit satu per satu.
- Debian ARM64, mGBA, SDL dan Lua proyek. Checkout saudara `gbaduo-companions` dipasang hanya-baca, jaringan container dimatikan. 97 file GBA dan 3 GBC, 99 CRC unik. Setiap kasus memuat ROM dan memeriksa CRC mGBA, menjalankan satu frame awal dan 360 frame uji. Tidak ada input untuk menamatkan game. Boot 100/100 hanya membuktikan pemuatan dan loop awal.
- 122 percobaan pack berdasarkan kode ROM termasuk varian, di antaranya 12 memakai salinan save senama. 114 sukses, 6 ditolak pemeriksaan ROM, 2 gagal pada parser. Uji memasang direktori, mengaitkan pack, menjalankan frame dan memeriksa surface 538×468, 960×540 dan 540×619. Tidak memberi izin penulisan RAM. Surface valid belum menjamin konten benar.
- Dari 66 ID katalog dan 67 manifest lokal, 65 ID beririsan. 63 ID lokal punya kandidat ROM, 62 berhasil, termasuk 60 ID katalog. Android memproses 67 manifest dan layout, satu peringatan CSS pada Koyote Wario. Lihat [log parser](build/debian-arm64/replay/android-manifests.tsv).
- Empat ID lokal tanpa pasangan kode ialah `koyote-lady-sia-royal-chronicle`, `koyote-wario-treasure-terminal`, `mario-land-2-companion`, `star-wars-episode-iii-companion`. Katalog juga memiliki `wario-land-4-companion` yang tidak ditemukan dengan ID itu secara lokal. Dua ID lokal di luar katalog ialah `shin-megami-tensei-ii-companion` dan `pokemon-unbound-simple-companion`.
- Satu kasus per pack yang sukses, mengutamakan salinan save. Bila hanya ada satu aksi dengan `openEarly`, uji menekannya (45 kasus). 46 snapshot memiliki `ready=true`, 16 masih `false`. Renderer Android asli `CompanionScreen` via Robolectric API 34 mdpi menerima snapshot, state UI dan sprite Linux yang sama pada 538×468. Tidak ada permintaan sprite gfx yang hilang. Ini mengisolasi render. Belum ada perbandingan dua runtime Lua atau emulasi Android independen. Waktu animasi dan font bisa memengaruhi piksel.
- Referensi UI berasal dari tangkapan proyek dan build ARM64 yang sudah ada. CTest host 6/6, Gradle PackAuditTest sukses. Ambang `tests/compare_packs.py` ialah rata-rata selisih absolut RGB ≤4/255. Ambang ketat mengizinkan ≤0,2% piksel dengan selisih kanal >40. Angka ketat untuk Library dan Settings merupakan perbandingan tambahan.

| Kelompok | Pasangan | Lolos rata-rata | Lolos ketat |
|---|---:|---:|---:|
| Library dan Settings | 19 | 19 | 2 |
| Katalog, browser, widget dan contoh pack | 7 | 7 | 0 |
| Pack asli setelah openEarly | 45 | 6 | 1 |
| Pack asli lainnya | 17 | 13 | 0 |

## Prioritas 1 · masalah yang direproduksi

### The Minish Cap v3.3.6

Kasus 106 BZMP CRC E8637292 dan 109 BZME CRC ABCEBBB1 gagal dengan `Invalid pack JSON`. Di `src/pack_store.cpp:58–60,116` manifest dan layout melalui `json_tokener_parse`. Layout JSON valid memiliki kedalaman 36 menurut traversal hingga nilai daun. Pada file yang sama json-c bawaan gagal, batas 32 memberi `nesting too deep`, batas 64 berhasil. Kedua ROM kemudian lolos hingga render pada binary diagnostik dengan parser 64. Hasil diagnostik tidak dihitung sebagai kelulusan aplikasi. Pertahankan batas eksplisit, beri pesan nama file dan alasan, lalu uji layout pada dan di atas batas.

Enam penolakan lainnya terpisah. Kasus 158, 159, 166, 167 mencoba pack Unbound pada dua CRC FireRed, 177 mencoba Light Platinum pada Ruby, dan 185 mencoba FireRed Simple pada ROM modifikasi. Kode BPRE atau AXVE saja tidak cukup. Pertahankan pemeriksaan CRC, revisi dan probe Lua.

### Tinggi panel dan penempatan konten

| Kasus | Android | Linux | RGB | Piksel >40 |
|---|---|---|---:|---:|
| 153 Mother 3 · Goods | [Panel penuh](build/audit/a37.png) | [Panel menyusut jadi garis](build/audit/l37.png) | 135,77 | 68,91% |
| 156 Pokémon FireRed · Bag | [Navigasi bawah](build/audit/a38.png) | [Navigasi naik, area bawah kosong](build/audit/l38.png) | 86,83 | 56,16% |
| 186 Pokémon Unbound | [Android](build/audit/a49.png) | [Linux](build/audit/l49.png) | 96,74 | 48,81% |
| 161 Pokémon Emerald | [Android](build/audit/a40.png) | [Linux](build/audit/l40.png) | 77,08 | 56,35% |

Periksa propagasi tinggi terukur dari `pages` ke anak `flex: 1`, ukuran minimum, lalu hitung ulang target sentuh. Mother 3 memakai rantai itu di `style.css:27–41`. Ini hipotesis untuk penyusutan panel. Perbedaan CSS yang sudah jelas ialah distribusi `align-content` di Android `companion/layout/LayoutEngine.kt:226–234,575` dan `LayoutModel.kt:207`. Linux `src/pack_layout.cpp:623–627,709–811` tidak membaca properti itu, hanya memeriksa wrap aktif serta memecah baris horizontal. 22 file style.css lokal menyebut properti ini. Angka tersebut tidak berarti semua 22 kasus rusak karenanya. Tambahkan uji widget berisi beberapa baris, wrap-reverse, grid dengan ruang sisa, dan anak flex bersarang.

## Prioritas 1 · perbedaan fungsi dari kode

Jalur Kotlin di bawah relatif terhadap `app/src/main/java/com/khumam/gbaduo`. Jalur `src/` relatif terhadap `linux/`. Temuan berikut berasal dari pembacaan kode, belum diuji dengan akun atau perangkat fisik.

| Area | Android | Linux dan dampak |
|---|---|---|
| Rewind | `emu/EmuThread.kt:253–272,657` menyimpan 900 frame, mundur 1–4 langkah, membuang audio dan menjeda evaluasi achievement. | `src/player.c:388–408,430` menampung 180 state tiap 4 frame, lalu tetap memanggil pack, audio dan `ra_frame`. `src/achievements.cpp:202–206` mengevaluasi frame. Risiko audio ulang dan progres softcore saat rewind perlu diuji. Belum ada bukti unlock keliru. |
| Keluar sementara | `player/PlayerActivity.kt:631–655` pause, menandai away, meminta autosave dan menghentikan hitung waktu di latar. | `src/player.c:268–269,414,456` hanya meminta mirror saat fokus hilang. Game dapat tetap maju dan waktu bertambah. Auto state ditulis saat keluar normal. Uji suspend saat autosave aktif dan perpindahan fokus antarjendela milik aplikasi. |
| Pilihan pack dan save | `storage/SaveSync.kt:19–22,245,310–316` menyelaraskan game.sav, slot dan pack.json termasuk penghapusan pilihan pack. | `src/sync.cpp:74–96` menyelaraskan save, slot dan auto tersendiri. `src/pack_store.cpp:161–171` menyimpan pilihan di CRC.pack di luar daftar itu. Pilihan atau pelepasan pack tidak ikut berpindah. Jangan menyalin persetujuan tulis atau persetujuan region sebagai bagian pilihan. |
| Impor saat SD tidak tersedia | `settings/GameSettingsActivity.kt:236–250` bisa mengimpor lokal dan memberi tahu sinkronisasi tertunda. | `src/settings.cpp:363–371` memanggil sync_library sebelum impor. Jika folder gagal dibuka, impor dapat berhenti. Kesalahan sesudah impor berpotensi membingungkan status lokal. Uji direktori sementara, simulasikan SD terlepas dan periksa cadangan. |

## Prioritas 2 · interaksi dan tampilan aplikasi

| Area | Selisih yang perlu ditutup | Bukti |
|---|---|---|
| Quick Menu | Android menampilkan dialog kartu, Show Companion, achievement, shader, tilt-shift, integer scaling dan kontrol kecepatan. Linux menampilkan satu baris berbahasa Inggris, Resume, Save, Load, Next slot, pemulihan sebelum perubahan pack bila tersedia, Exit. Beberapa fungsi tersedia lewat hotkey atau Settings. | `player/QuickMenu.kt:45–81`, `src/player.c:275–311,367–370`, `src/picture.cpp` |
| Slot | Android menampilkan slot 1–9 berikut waktu atau status kosong, Auto bila ada, dan state sebelum pack untuk Load. Linux menggilir nomor tanpa daftar, waktu dan pemilihan Auto manual. | `player/QuickMenu.kt:107–131`, `src/player.c:299–307,375–386` |
| Fast-forward | Android memilih 2×, 3×, 4× dan memproses audio sesuai kecepatan. Linux memakai periode 3× dan membatasi antrean audio. | `emu/AudioOut.kt:142–168`, `src/player.c:77–88,438–439` |
| Library dan Settings | Android menerima tap baris, tap cartridge, geser carousel dan tap kartu pengaturan. Linux menangani controller dan keyboard, sedangkan pointer di Settings difokuskan pada browser pack dan editor touch. Kontrol sentuh dalam game sudah terpisah. | `library/ui/GameList.kt:95`, `CartridgeCarousel.kt:63,166`, `settings/PixelPage.kt:194–203`, `src/library.cpp:136–171`, `src/pages.cpp:306–366` |
| Layar sempit | Android mengatur ulang jarak pada layar sempit. Linux membatasi kanvas logis umum ke lebar 600–1440 dan tinggi 480–540. Periksa ukuran teks dan crop di handheld 4:3, portrait dan dua layar. | `library/LibraryActivity.kt:115,215–263`, `src/view.cpp:726–727` |
| RetroAchievements | Android menangani unlock, tamat, kesalahan server, putus dan tersambung lagi. Callback Linux hanya mengolah unlock, lalu label dibatasi 32 byte. Login, daftar dan pembatasan Hardcore tetap ada. | `app/src/main/cpp/achievements.c:202–225`, `src/achievements.cpp:145–150`, `src/player.c:408–412` |
| Validasi manifest | Android membatasi versi varian 0–255 dan menolak daftar gameCode varian kosong. Linux mengecek keberadaan field saat instalasi dan mengonversi versi saat pencocokan. Tambahkan kasus negatif instalasi. | `companion/PackManifest.kt:196–217`, `src/pack_store.cpp:107–111,126–141` |

## Bagian yang sudah ada dan batas verifikasi

- **Library** memiliki list dengan informasi cartridge di kiri dan shelf. Galat RGB list 2,80, shelf 2,97. Piksel berbeda di atas ambang kanal masing-masing 2,91% dan 3,11%. Tidak ada bukti keduanya identik di semua resolusi.
- **Settings dan Game Settings** masing-masing 1,15 dan 1,01. Fixture juga mencakup controller, mapping, hotkeys, touch layout, cover, scraping, providers, artwork, SteamGridDB, mirror, cheats, shader, folder, About dan RA. Jalur patch IPS/UPS/BPS, impor save dan pengaturan per game ada di kode. Tangkapan halaman tidak menguji semua dialog, kondisi gagal, persistensi dan operasi file.
- **Browser** memiliki katalog, preview, detail, instalasi, update, hapus, pilihan per CRC dan download latar di `src/pack_browser.cpp`, `pack_menu.cpp`, `pack_store.cpp`. Referensi katalog 0,92 dan browser 1,79. Audit offline ini memakai direktori lokal dan tidak menguji server, batal unduh, update saat jaringan putus, rollback atau semua ZIP.
- **Runtime** memiliki Lua, pembacaan memori, izin tulis, backup, Wide, Ambient, gesture dan navigasi overlay. Uji ini belum membandingkan penulisan RAM, perubahan scene, semua tab, drag/drop, animasi, teks IME, battle, inventori berisi data, pemulihan setelah crash, shader GPU, latensi audio, dua layar fisik, layanan scraping, update aplikasi atau RA online.
- **Urutan verifikasi berikutnya** jalankan kembali 106/109 tanpa binary eksperimen, jadikan 153 dan 156 tes regresi geometri serta hit area, lalu uji rewind dan pause, perjalanan save Android → Linux → Android, dan Quick Menu dengan controller. Ulangi di handheld Linux dan Android dengan ROM, save, ukuran viewport dan urutan input yang sama.

## Menjalankan ulang

Gunakan direktori hasil baru atau arsipkan hasil lama dahulu. Dibutuhkan build CMake Makefiles target `pack_live` beserta font dan aset di direktori executable. Sumber ROM dan pack berada di checkout saudara. Perintah pertama dan kedua berjalan dalam container dengan mount yang sama seperti build ARM64, `/real` hanya-baca dan `/out` mengarah ke `linux/build/debian-arm64`.

```sh
sh /src/linux/tests/audit/run.sh /out/build /real /out/audit
AUDIT_MODE=replay sh /src/linux/tests/audit/run.sh /out/build /real /out/replay
python3 /src/linux/tests/audit/depth.py /real/zelda-the-minish-cap-companion/layout.json
```

Dari root repo di host dengan Gradle cache tersedia, Pillow dan fixture BMP Linux sudah dibangun.

```sh
./gradlew --offline --max-workers=2 -I linux/tests/audit/audit.gradle :app:testDebugUnitTest --tests '*PackAuditTest'
cd linux
python3 tests/compare.py build/debian-arm64/build
python3 tests/compare_packs.py build/debian-arm64/build
python3 tests/audit/report.py
```

Gambar, snapshot dan matriks nama ROM berada di build lokal yang diabaikan Git. File tersebut dapat hilang saat membersihkan build. Jangan mendistribusikan data save atau aset game bersama kode.
