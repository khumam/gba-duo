# Uji visual Companion Pack

Untuk menjalankan tes tambahan Ambient, gunakan `pack_live` dengan ROM Sword of Mana (AVSE atau AVSP) atau Summon Night (AB4E) dan pack pasangannya. Tes mengaktifkan Ambient di folder sementara, memeriksa 60 frame kedalaman per ROM, lalu melepas probe. Layar judul dapat mengembalikan `nil` dari Lua. Tes shader `shader_effects` menguji arah bayangan dan pemrosesan gambar secara terpisah dengan masukan terkontrol. Pada build GLES, aktifkan juga uji komposisi satu frame ROM dengan cahaya uji, ukuran 800 × 533 dan tilt-shift ringan.

```sh
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy EGL_PLATFORM=surfaceless GBADUO_TEST_GLES=1 ./pack_live /real
```

Uji ini memerlukan checkout `gbaduo-companions` di sebelah repo aplikasi. Simpan seluruh hasil di direktori build lokal. Hasil dapat memuat nama ROM, data game dan aset pack.

## Pengambilan data Linux

Gunakan build CMake Unix Makefiles yang telah membangun target `pack_live`, lengkap dengan font. Jalankan CTest untuk mengisi tangkapan UI. Contoh ini memakai checkout sumber di `/src`, direktori `linux/build/debian-arm64` di `/out`, dan checkout companion hanya-baca di `/real`. Gunakan folder hasil baru untuk tiap pengujian.

```sh
cmake --build /out/build -j 6
ctest --test-dir /out/build --output-on-failure
export AUDIT_WORKERS=4
sh /src/linux/tests/audit/run.sh /out/build /real /out/verified/audit
AUDIT_MODE=replay sh /src/linux/tests/audit/run.sh /out/build /real /out/verified/replay
AUDIT_MODE=layouts sh /src/linux/tests/audit/run.sh /out/build /real /out/verified/layouts
```

- `audit` menjalankan proses mGBA terpisah per kasus. Cocokkan kode dari header dahulu. Pemeriksaan CRC, revisi dan probe pack tetap berjalan. Salin save senama ke direktori sementara. Jangan memberikan izin tulis RAM.
- `replay` memilih satu kasus berhasil per pack dan mengutamakan kasus dengan save. Jika tersedia satu target dengan aksi openEarly, aktifkan agar panel game ikut diuji.
- `layouts` opsional untuk pack tanpa kode ROM yang cocok. Fixture Classic digunakan untuk membuka lingkungan uji pada ROM BPRE. Hanya pohon layout dan style pack sasaran yang dirender dengan data kosong. Tidak ada skrip pack sasaran yang dieksekusi. Hasil ini tidak menguji kompatibilitas game.

## Render Android dan laporan

Jalankan dari direktori utama repo aplikasi dengan Gradle cache dan Python Pillow. Parameter terakhir reporter opsional untuk membandingkan dengan audit lama. Gambar lama hanya disertakan bila piksel acuan Android identik.

```sh
GBADUO_AUDIT_REPLAY="$PWD/linux/build/debian-arm64/verified/replay" \
  ./gradlew --offline --max-workers=2 -I linux/tests/audit/audit.gradle \
  :app:testDebugUnitTest --tests '*PackAuditTest'
cd linux
python3 tests/audit/report.py build/debian-arm64/verified build/parity build/audit
```

Buka `build/parity/index.html`. Filter ROM menunjukkan pengujian dengan game. Filter Layout menunjukkan pengujian data kosong. Filter UI menunjukkan fixture antarmuka. Kolom `exact` dalam `visual.tsv` memeriksa kesamaan semua piksel RGB. Ambang rata-rata dan ketat mengikuti `tests/compare_packs.py`. Perbandingan ini menguji satu keadaan visual pada ukuran tetap per pack. Untuk membandingkan logika runtime secara independen diperlukan pengambilan data di Android dengan ROM, save, input dan frame yang sama.

## Achievements dan peluncuran eksternal

Dari root proyek, jalankan tes Android dengan Robolectric SDK 34 dan pengujian CTest `library_navigation` di build Linux. Ganti path direktori build bila perlu. Skrip pembanding memerlukan Pillow.

```sh
./gradlew --offline --max-workers=2 -I linux/tests/audit/audit.gradle :app:testDebugUnitTest \
  --tests '*CatalogReferenceTest' --tests '*AchievementAuditTest' --tests '*AchievementsActivityTest' \
  --tests '*QuickMenuAchievementsTest' --tests '*AchievementPopupsTest' \
  --tests '*LaunchIntentResolverTest' --tests '*LegacyMigrationTest'
python3 linux/tests/audit/compare_achievements.py linux/build/android-achievements \
  linux/build/debian-arm64/build linux/build/p2-comparison --strict
```

Buka `linux/build/p2-comparison/index.html` untuk memeriksa tujuh pasangan gambar termasuk Quick Menu, slot simpan dan muat, serta konfirmasi keluar. Setiap pasangan memakai data achievement offline yang sama, bahasa Inggris, fokus kontroler dan ukuran 960 × 540. Skrip menghitung rata-rata selisih absolut kanal RGB dan persentase piksel dengan selisih di atas 24 dan 40 pada setidaknya satu kanal. Opsi `--strict` gagal jika lebih dari 0,2% piksel berselisih di atas 40. Perhitungan mencakup seluruh layar, termasuk latar. Gambar popup diambil saat stabil tanpa badge. Pengujian pemuatan badge terpisah menghasilkan `achievement-badge.bmp`.

Untuk jalur ROM asli, jalankan `tests/launcher_live.py` dan `pack_live` sesuai README Linux. Jalankan di Linux untuk menguji pergantian ROM antarproses. Tes menggunakan direktori save sementara.

### Uji hotplug Linux tanpa perangkat tambahan

Target `display_live` hanya dibuat untuk build Linux dengan pengujian aktif. Jalankan dari folder build dengan ROM lokal. Contoh untuk checkout yang dipasang read-only di `/real`:

```sh
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy timeout 20 ./display_live "/real/ROMs/Pkmn FireRed v1.0 (Cleaned).gba"
```

Tes memakai player dan window SDL asli, dengan simulasi daftar monitor, batas tampilan dan event melalui linker khusus binary tes. Pemeriksaan meliputi pembuatan kartu saat peluncuran eksternal, jumlah window, kondisi tersembunyi saat fokus hilang, pemulihan dan pelepasan layar kedua dalam ketiga mode. Tes ini tidak mengukur orientasi layar, fokus compositor atau input sentuh pada perangkat fisik.

`pack_live` juga menguji hook frame pada Minish Cap EU dan US serta Pokémon Unbound bila ROM dan pack tersedia. Opsi global diaktifkan dalam folder sementara. Semua prompt ditolak. Periksa log `frame prompt + deny OK` untuk mengetahui pasangan yang benar-benar dijalankan.

## Shelf dan Browser dengan data lokal

Jalankan dari folder build Linux dengan `gbaduo-companions` terpasang hanya-baca di `/real`. Gunakan direktori hasil audit yang sama dengan `report.py` untuk menyimpan tangkapan integrasi.

```sh
GBADUO_REAL_LIBRARY=/real ctest -R library_navigation --output-on-failure
build_dir="$PWD"
mkdir -p /out/dialogs/live
cd /out/dialogs/live
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy LANG=C "$build_dir/pack_live" /real
```

Tes pertama menyalin ROM FireRed dan katalog ke folder sementara, memasang pack lokal dan membaca gambar dari `overview`. Tes kedua menjalankan mGBA, menguji slot 2 lewat Quick Menu, memeriksa salinan save, membatalkan penghapusan lalu menghapus pack dari folder sementara. Laporan memisahkan gambar integrasi Linux yang tidak memiliki acuan Android.

`CatalogReferenceTest` menangkap Browser dua kali. Acuan lama dibuat sesudah `render` tetapi sebelum `showStatus` dan `showNoPack`. Acuan `pack-browser-unassigned` memperlihatkan hasil setelah kedua fungsi berjalan. Kedua perbandingan memakai tangkapan Linux yang sama.
