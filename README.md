Сборка PDFium (динамическая libpdfium.so и статическая libpdfium.a)
===================================================================

Зачем это нужно
---------------
Готовая libpdfium.so из 3rdparty/ не экспортирует internal-символы
(CPDF_Font, CPDF_ToUnicodeMap и т.п.), а они нужны для пересборки cmap
встроенных (subset) шрифтов: у сабсетов macOS Quartz cmap построена по
кодам байтов PDF-потока, а не по Unicode, из-за чего Qt рисует неверные
глифы (запятая «,» показывается как «д», буквы наезжают друг на друга).
Статическая сборка libpdfium.a даёт доступ к internal API.

Но одной статической сборки мало. Ветка SETERE_init - это не один патч,
а четыре коммита поверх апстрима chromium/7869, и три из них добавляют
экспорты в публичный API, без которых редактор физически не может
выполнить часть операций. Все они уже внесены и лежат в ветке:

  30fd68a4e  ToUnicode CMap
            fpdfsdk/fpdf_edittext.cpp, public/fpdf_edit.h, BUILD.gn.
            FPDFFont_GetUnicodeToGIDMap() - таблица Unicode->GID,
            собираемая изнутри PDFium через CPDF_Font::UnicodeFromCharCode
            и GlyphFromCharCode. По ней пересобирается cmap сабсета
            в честную Unicode->GID (см. раздел "Патч PDFium" ниже).

  17903361c  gradient vector support
            fpdfsdk/fpdf_editimg.cpp, fpdfsdk/fpdf_editpage.cpp,
            public/fpdf_edit.h. Два расширения:
              - FPDFPageObj_HasShadingPattern() - объект это shading (оператор
                sh, FPDF_PAGEOBJ_SHADING) или залит/обведён shading-паттерном
                (PatternType 2);
              - FPDFPageObj_GetRenderedBitmap() - растеризация произвольного
                объекта (path/text/image/shading/form) в битмап с прозрачным
                фоном, с учётом матрицы, клипа, графических состояний и
                паттернов.
            Нужно для градиентных заливок (например, обложка
            "Окуляр-ГОСТ": /Pattern cs /Pa1 scn ... f с радиальным
            /ShadingType 3 и /FunctionType 3). Публичный векторный API
            отдаёт для них белый маркер вместо цвета, поэтому редактор
            (PdfDocument::buildRasterFallbacks()) рендерит такие объекты
            отдельно и встраивает как растровую подложку.

  15c078b86  SETERE: не терять одиночные пробельные текстовые объекты
            core/fpdftext/cpdf_textpage.cpp. У глифа пробела bbox пустой
            (ширина 0), и ProcessTextObject отбрасывал объект по
            kSizeEpsilon - явный пробел терялся при чтении текста.
            Задача 70256436: экспорт редактора вставляет пробельные
            объекты в зазор между словами, и без этого слова слипаются
            ("информацияо").

  341e2b37a  Режим: Вставлять space между отдельными словами при экспорте
            core/fpdftext/cpdf_textpage.cpp,
            core/fpdftext/cpdf_textpage_globals.h (новый файл),
            fpdfsdk/fpdf_view.cpp, public/fpdfview.h.
            Правка из 15c078b86 переведена из безусловной в
            включаемую: глобальный рантайм-флаг pdfium::KeepSpaceTextObjects()
            и экспорт FPDF_SetKeepSpaceTextObjects(FPDF_BOOL). По умолчанию
            выключено (прежнее поведение PDFium), редактор включает его
            только там, где сам вставляет пробелы при экспорте.

Сводка: от апстрима отличаются 9 файлов (+314/-3):
  BUILD.gn, public/fpdf_edit.h, public/fpdfview.h,
  fpdfsdk/fpdf_edittext.cpp, fpdfsdk/fpdf_editimg.cpp,
  fpdfsdk/fpdf_editpage.cpp, fpdfsdk/fpdf_view.cpp,
  core/fpdftext/cpdf_textpage.cpp,
  core/fpdftext/cpdf_textpage_globals.h (новый).

Итого две причины, по которым своего PDFium не обойтись:
  1. доступу к internal API для пересборки cmap (статическая сборка);
  2. отсутствующим в стоковом PDFium возможностям (Unicode->GID, растр
     shading-объектов, сохранение пробельных объектов) - они оформлены
     как SETERE-расширения публичного C API, поэтому проект остаётся
     на C++17 и не зависит от внутренних заголовков.

Где лежат исходники
-------------------
/home/vitaly/TBI/pdfium_workspace/pdfium
(ветка SETERE_init, chromium/7869 - версия 150.0.0.7869, совпадает с
предсобранной в 3rdparty/pdfium-v8-linux-150.0.0.7869-x64).
Git: https://gitlab.on-linux.ru/desktop/pdfium (remote "setere").

Список коммитов поверх апстрима:
  git log --oneline chromium/7869..SETERE_init

Требования
----------
- depot_tools (gn): /home/vitaly/depot_tools/gn
- Исходники уже содержат собранный LLVM-тулчейн
  (third_party/llvm-build/Release+Asserts/bin/clang++).
- Сборка/запуск происходят в Docker со свежим glibc (не Астра 1.7).
- Машина сборки — x86-64 Linux, 12+ ядер (полная пересборка ~10-20 мин,
  инкрементальная после правки одного fpdfsdk-файла — секунды).

Важно про C++20
---------------
Внутренние заголовки PDFium 150 используют C++20 (requires-ограничения в
core/fxcrt/fx_memory_wrappers.h). Если код проекта напрямую включает
internal-заголовки PDFium (core/fpdfapi/font/cpdf_font.h и т.п.), то
соответствующий TU должен компилироваться со стандартом C++20 (QMAKE_CXXFLAGS += -std=c++20),
иначе будет ошибка "a type specifier is required for all declarations".
Основной путь (рекомендуемый) — НЕ тащить internal-заголовки в проект,
а использовать добавленную в PDFium C-функцию FPDFFont_GetUnicodeToGIDMap()
(см. ниже), которая инкапсулирует internal API. Тогда проект остаётся на
C++17 и линкуется со статической библиотекой как обычно.

Патчи PDFium (уже внесены в исходники)
--------------------------------------
Существующая логика PDFium не тронута, всё добавлено как SETERE-расширения
публичного C API. Ниже - по расширениям, с указанием коммита.

1. Таблица Unicode->GID (коммит 30fd68a4e "ToUnicode CMap")
---------------------------------------------------------
fpdfsdk/fpdf_edittext.cpp (реализация, в конце файла):

   FPDF_EXPORT FPDF_BOOL FPDF_CALLCONV FPDFFont_GetUnicodeToGIDMap(
       FPDF_FONT font, uint32_t* buffer, size_t buffer_size, size_t* out_count);

   - Проходит по всем кодам символов PDF: 0..0xFF для простых шрифтов,
     0..0xFFFF для CID.
   - Для каждого кода получает Unicode из ToUnicode CMap
     (CPDF_Font::UnicodeFromCharCode) и GID из маппинга кодов в глифы
     (CPDF_Font::GlyphFromCharCode / CPDF_CIDFont::GlyphFromCharCode).
   - Пропускает коды без Unicode или с невалидным GID (<= 0).
   - buffer == NULL: только возвращает out_count (требуемое число пар).
   - Иначе пишет пары {unicode, gid} подряд (два uint32_t на пару)
     и возвращает out_count = число записанных пар.
   - Returns TRUE on success, FALSE on invalid arguments.

public/fpdf_edit.h (объявление, после FPDFGlyphPath_GetGlyphPathSegment).
BUILD.gn - чтобы fpdfsdk компилировался с доступом к internal-заголовкам.

Зачем: по этой таблице можно пересобрать cmap извлечённого subset-шрифта -
записать честную Unicode->GID cmap вместо "байтовой" cmap формата 6,
которую кладёт Quartz. Тогда Qt регистрирует сабсет с правильным
отображением символов.

2. Shading-объекты и растр произвольного объекта (17903361c)
------------------------------------------------------------
public/fpdf_edit.h:

   FPDF_EXPORT FPDF_BOOL FPDF_CALLCONV
   FPDFPageObj_HasShadingPattern(FPDF_PAGEOBJECT page_object);

   FPDF_EXPORT FPDF_BITMAP FPDF_CALLCONV
   FPDFPageObj_GetRenderedBitmap(FPDF_DOCUMENT document,
                                 FPDF_PAGE page,
                                 FPDF_PAGEOBJECT page_object,
                                 float scale);

   - HasShadingPattern: TRUE, если объект сам является shading-объектом
     (оператор sh, тип FPDF_PAGEOBJ_SHADING) либо залит/обведён
     shading-паттерном (PatternType 2).
   - GetRenderedBitmap: растеризация любого объекта (path/text/image/
     shading/form) с учётом матрицы, клипа, графических состояний и
     паттернов. Размер битмапа = bbox объекта * scale, фон прозрачный
     (PREMULTIPLIED), scale <= 0 трактуется как 1. Вызывающий обязан
     передать document (и page, если он есть) - без них результат неверный.
     Битмап принадлежит вызывающему, освобождается FPDFBitmap_Destroy().
     Возвращает NULL при ошибке.

Реализация: fpdfsdk/fpdf_editpage.cpp (HasShadingPattern) и
fpdfsdk/fpdf_editimg.cpp (GetRenderedBitmap).

Зачем: градиентная заливка не представима одним цветом, поэтому
FPDFPageObj_GetFillColor для таких объектов отдаёт белый маркер.
Пример - обложка "Окуляр-ГОСТ": /Pattern cs /Pa1 scn ... f с радиальным
/ShadingType 3 и /FunctionType 3. Редактор (PdfDocument::
buildRasterFallbacks(), вызывается из parsePage/createPageIndex) рендерит
такие объекты отдельно, добавляет их во встроенные изображения с
ImageSpan::isFallback и одновременно подавляет векторный путь через
PageData::unsupportedPathIndices. Остальной текст/пути/картинки остаются
вектором. Рендер всей страницы (ShowRenderedPage) при этом не
используется.

3. Сохранение одиночных пробельных текстовых объектов
   (15c078b86, затем 341e2b37a)
-----------------------------------------------------
core/fpdftext/cpdf_textpage_globals.h (новый файл):

   namespace pdfium {
   bool KeepSpaceTextObjects();
   void SetKeepSpaceTextObjects(bool keep);
   }  // namespace pdfium

public/fpdfview.h / fpdfsdk/fpdf_view.cpp:

   FPDF_EXPORT void FPDF_CALLCONV
   FPDF_SetKeepSpaceTextObjects(FPDF_BOOL keep);

core/fpdftext/cpdf_textpage.cpp, в обеих перегрузках ProcessTextObject:

   if (pTextObj->CountItems() == 0 ||
       (!pdfium::KeepSpaceTextObjects() &&
        fabs(pTextObj->GetRect().Width()) < kSizeEpsilon)) {
     return;
   }

   - Раньше (и по умолчанию сейчас) объект отбрасывался, если ширина bbox
     меньше kSizeEpsilon. У глифа пробела bbox пустой (ширина 0), поэтому
     явный пробел терялся.
   - Объекты без символов (CountItems() == 0) пропускаются всегда.
   - Флаг глобальный, по умолчанию false - то есть поведение PDFium не
     меняется, пока вызывающий код не включит его явно.

Зачем: экспорт редактора вставляет пробельные текстовые объекты в зазор
между словами (задача 70256436). Без этого PDFium их не читает и слова
слипаются ("информацияо"). Флаг включается редактором только там, где
пробелы вставляются намеренно, чтобы не сломать обычное чтение чужих
PDF.

Как собрать
-----------
cd /home/vitaly/TBI/pdfium_workspace/pdfium

Создать конфигурацию out/Static (args.gn):

  # Статическая сборка PDFium для доступа к internal API
  pdf_enable_v8 = false
  pdf_enable_xfa = false
  is_component_build = false
  pdf_is_standalone = true
  pdf_is_complete_lib = true
  is_debug = false
  use_debug_fission = false
  clang_use_chrome_plugins = false
  treat_warnings_as_errors = false
  # Отключаем CREL (секции .crel.*) — иначе GNU ld не сможет линковать
  use_lld = false
  # Используем системную libstdc++ вместо встроенной libc++ (std::__Cr)
  use_custom_libcxx = false
  use_custom_libcxx_for_host = false
  # sysroot ОБЯЗАТЕЛЕН: со системной glibc 2.38+ glibc-заголовки включают
  # C23-перенаправления strtol/strtoll/sscanf/wcstoll -> __isoc23_*, и
  # получившийся libpdfium.so требует glibc 2.38 (на CI/целевых
  # AstraLinux/RED OS символов нет -> undefined reference __isoc23_wcstoll).
  # bullseye sysroot (glibc 2.31) таких перенаправлений не делает.
  # Флаг -std=gnu17 НЕ помогает: _GNU_SOURCE (его передаёт сборка, а hb.hh
  # определяет сам) включает _ISOC2X_SOURCE независимо от стандарта.
  use_sysroot = true

Сгенерировать и собрать:

  /home/vitaly/depot_tools/gn gen out/Static
  ninja -C out/Static -j$(nproc) obj/libpdfium.a

Результат: out/Static/obj/libpdfium.a

Инкрементальная пересборка после правки fpdfsdk/fpdf_edittext.cpp
(например, если функция менялась):
  ninja -C out/Static -j$(nproc) obj/libpdfium.a
(пересоберётся только изменённый файл + переархивирование, быстро).

ПОЛНЫЙ сборочный архив (обязательно!)
-------------------------------------
libpdfium.a содержит только "ядро" PDFium; зависимости (freetype, lcms2,
openjpeg, icu, harfbuzz, zlib, jpeg, partition_alloc и т.д.) собраны как
отдельные .o в out/Static/obj. Для линковки ОДНОЙ библиотекой собираем
полный архив из всех объектов:

  rm -f out/Static/libpdfium_full.a
  ar rcs out/Static/libpdfium_full.a $(find out/Static/obj -name "*.o")

Важно: полный архив пересобирать ПОСЛЕ каждой пересборки libpdfium.a,
иначе новая функция не попадёт в libpdfium_full.a.

Результат: out/Static/libpdfium_full.a (~30 МБ).

СБОРКА МОНОЛИТНОГО libpdfium.so (V8+XFA, как официальная)
--------------------------------------------------------
Проект линкует динамическую libpdfium.so, поэтому нужен единый .so с V8+XFA.
Конфигурация out/StaticV8XFA/args.gn:

  clang_use_chrome_plugins = false
  is_component_build = false
  is_debug = false
  pdf_enable_v8 = true
  pdf_enable_xfa = true
  pdf_is_standalone = true
  pdf_is_complete_lib = true
  pdf_use_partition_alloc = false
  target_cpu = "x64"
  target_os = "linux"
  treat_warnings_as_errors = false
  v8_enable_i18n_support = false
  v8_use_external_startup_data = false
  use_sysroot = true          # ОБЯЗАТЕЛЬНО, см. ниже про __isoc23_*
  v8_monolithic = true
  v8_monolithic_for_shared_library = true
  extra_defines = "COMPONENT_BUILD"   # объявлен, но GN его игнорирует; реальный
                                      # COMPONENT_BUILD добавлен патчем в BUILD.gn

Сборка (на 4-6 ядрах: V8 прожорлив по памяти, на 12 была OOM):

  /home/vitaly/depot_tools/gn gen out/StaticV8XFA
  /home/vitaly/depot_tools/ninja -C out/StaticV8XFA -j4 \
      obj/libpdfium.a obj/v8/libv8_monolith.a

ВАЖНО: после смены args.gn (в т.ч. use_sysroot) меняется командная строка
компиляции, поэтому ninja пересобирает ВСЁ, инкрементально не выйдет.

Слинковать единый .so (LLD из бандла; libc++ — статически):

  cd out/StaticV8XFA
  CLANG=../../third_party/llvm-build/Release+Asserts/bin/clang++
  $CLANG -shared -fuse-ld=lld -Wl,-soname=libpdfium.so -nostdlib++ \
    --sysroot=../../build/linux/debian_bullseye_amd64-sysroot \
    -Wl,--gc-sections -Wl,--as-needed -Wl,-z,noexecstack -Wl,-z,relro \
    -Wl,--icf=all -Wl,--undefined-version -Wl,--allow-multiple-definition \
    -Wl,--whole-archive obj/libpdfium.a obj/v8/libv8_monolith.a \
    -Wl,--no-whole-archive \
    obj/buildtools/third_party/libc++/libc++.a \
    obj/buildtools/third_party/libc++abi/libc++abi.a \
    -lpthread -ldl -lm -lrt \
    -o libpdfium.so

  # --allow-multiple-definition нужен из-за одноимённых .o (jpeg,
  # partition_alloc, v8 и т.п.) внутри obj/libpdfium.a; линкер берёт первый.
  # Линковать именно obj/libpdfium.a + obj/v8/libv8_monolith.a, а НЕ слитый
  # libpdfium_full.a: в последнем лежат ещё объекты tool-генераторов с теми же
  # именами (напр. bytecodes.o), и whole-archive даёт duplicate symbol.

Установить в проект:
  cp out/StaticV8XFA/libpdfium.so \
     /home/vitaly/TBI/pdftoolbox-dialogs/3rdparty/pdfium-v8-linux-150.0.0.7869-x64/lib/

Проверка нового .so (на CI-ошибку __isoc23_*):
  nm -D libpdfium.so | grep -c isoc23     # должно быть 0
  readelf -V libpdfium.so | grep -oE "GLIBC_[0-9.]+" | sort -Vu | tail -1
                                          # максимум GLIBC_2.17 (bullseye)
  nm -D libpdfium.so | grep -c " T FPDF"  # ~430 экспортов
   nm -D libpdfium.so | grep -c " T FPDF"  # ~430 экспортов

Проверка, что в .so попали все SETERE-расширения (должно быть по 1):
   nm -D libpdfium.so | grep -c GetUnicodeToGIDMap
   nm -D libpdfium.so | grep -c HasShadingPattern
   nm -D libpdfium.so | grep -c GetRenderedBitmap
   nm -D libpdfium.so | grep -c SetKeepSpaceTextObjects

Проверки
--------
1. Internal-символы на месте:
     nm out/Static/obj/libpdfium.a | grep -E "UnicodeFromCharCode|GlyphFromCharCode|CPDF_ToUnicodeMap6Lookup"
   Ожидаем символы _ZNK9CPDF_Font19UnicodeFromCharCodeEj,
   _ZN15CPDF_SimpleFont17GlyphFromCharCodeEjPb,
   _ZN12CPDF_CIDFont17GlyphFromCharCodeEjPb, _ZNK17CPDF_ToUnicodeMap6LookupEj.

2. НЕТ встроенной libc++ (std::__Cr):
     nm -u out/Static/obj/libpdfium.a | grep -c "std::__Cr"   # должно быть 0

3. НЕТ секций .crel (иначе GNU ld не слинкует):
     grep -c "crel" out/Static/toolchain.ninja   # должно быть 0

4. Тестовая линковка системным gcc (GNU ld) — обязательна:
     cd /tmp/opencode
     cat > test_link.c <<'EOF'
     #include <fpdfview.h>
     int main(void) { FPDF_InitLibrary(); FPDF_DestroyLibrary(); return 0; }
     EOF
     gcc -c test_link.c -I/home/vitaly/TBI/pdftoolbox-dialogs/3rdparty/pdfium-v8-linux-150.0.0.7869-x64/include -o test_link.o
     gcc test_link.o -o test_link \
        /home/vitaly/TBI/pdfium_workspace/pdfium/out/Static/libpdfium_full.a \
        -lpthread -ldl -lm -lstdc++
     ./test_link   # exit code 0

Подключение в проект
--------------------
1. Скопировать архив в 3rdparty (например):
     cp /home/vitaly/TBI/pdfium_workspace/pdfium/out/Static/libpdfium_full.a \
        /home/vitaly/TBI/pdftoolbox-dialogs/3rdparty/pdfium-static/libpdfium_full.a

2. В PdfQuickActions/depends/pdfium.pri (unix:) заменить динамическую
   libpdfium.so на статическую libpdfium_full.a:
     - LIBS += -L"$$DIALOG/3rdparty/$$PDFIUM/lib" -lpdfium
     + LIBS += "$$DIALOG/3rdparty/pdfium-static/libpdfium_full.a" -lpthread -ldl -lm
   (флаг -lpdfium убрать, чтобы не тянуть динамическую .so)

Следующие шаги (в коде редактора)
---------------------------------
В 3rdparty/editor/src/textextractionstage.cpp::registerEmbeddedFont():

1. Получить FPDF_FONT из FPDFTextObj_GetFont() (уже есть).
2. Вызвать FPDFFont_GetUnicodeToGIDMap(font, NULL, 0, &count), чтобы узнать
   число пар, выделить буфер, вызвать повторно и заполнить.
3. Пересобрать cmap извлечённого TTF: заменить cmap-таблицу на format 4
   (Unicode->GID) из полученных пар, пересчитать checkSumAdjustment.
   Для простых шрифтов и CID-шрифтов таблица строится одинаково.
4. Записать пересобранный TTF в ~/.setere/tmp/fonts и зарегистрировать
   через QFontDatabase::addApplicationFont как сейчас.

При этом устаревают (можно удалить после проверки):
- fontDataHasCmap() (проверка наличия cmap в сабсете) — больше не нужна,
  cmap строится самим.
- FontRegistry::addCmapFamily() / findCmapFamily() и конфиг
  cidCmapSiblingFallback — подстановка WinAnsi-близнеца для CID-сабсетов
  без cmap больше не нужна: пересобранный cmap работает и для CID.