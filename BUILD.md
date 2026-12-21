# Сборка VIRGIL

Этот документ описывает сборку 0.9.0 для Windows x64. Результат — `VIRGIL.vst3`, программа для меню и настройки FL `VIRGIL.exe` и диагностика `VIRGIL-Check.exe`. Автономный установщик собирается при упаковке с LLVM-MinGW. Сборка не копирует плагин в системную папку.

`tools/midi.rc` встраивает `scripts/VIRGIL/device_VIRGIL.py` как ресурс RCDATA 101 и `tools/Import.manifest` как [манифест приложения](https://learn.microsoft.com/en-us/windows/win32/sbscs/application-manifests) с поддержкой Windows 11 и уровнем asInvoker. При изменении ресурсов пересобери VirgilImport или повтори `tools/build-check` для кросс-сборки. Перед упаковкой сверяем оба ресурса с исходниками. В архив входит также отдельная копия скрипта для ручной установки.

Для двустороннего транспорта используются системные WinMM и COM. Для автоматического создания портов во время работы требуются Windows MIDI Services с Loopback. Дополнительный SDK в сборку не входит. В оба архива кладём `scripts/VIRGIL/device_VIRGIL.py` из того же дерева исходников. В диагностический добавляем `tests/controller_test.py`. Включи их в проверку SHA-256.

| Компонент | Версия |
| --- | --- |
| C++ | C++20 |
| JUCE | [8.0.12](https://github.com/juce-framework/JUCE/tree/8.0.12) с VST3 SDK 3.8.0 в составе JUCE |
| ARA SDK | [releases/2.2.0](https://github.com/Celemony/ARA_SDK/tree/releases/2.2.0), коммит `e723ce48a917b1ce2d7851c78e468f36b51ea151` |
| Сборка с MSVC | Visual Studio 2022 с Desktop development with C++, Windows SDK, Git, CMake 3.24 или новее |
| Экспериментальная кросс-сборка | [LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215), UCRT |

## Visual Studio

Это подготовленный путь для MSVC. Его ещё предстоит проверить на отдельной установке Visual Studio. Команды выполняются из корня репозитория в PowerShell.

```powershell
git clone --branch 8.0.12 --depth 1 https://github.com/juce-framework/JUCE.git deps/JUCE
git clone --branch releases/2.2.0 --depth 1 https://github.com/Celemony/ARA_SDK.git deps/ARA_SDK
git -C deps/ARA_SDK submodule update --init --depth 1 ARA_API ARA_Library
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release --target VirgilCheck
ctest --test-dir build -C Release --output-on-failure
```

Цель `VirgilCheck` также собирает `Virgil_VST3` и `VirgilImport`. Для сборки без тестов выбери эти две цели. В Visual Studio результат VST3 может представлять собой каталог. При установке копируй пакет полностью. Для отладки используй конфигурацию Debug с PDB. Проверь архитектуру DLL и EXE через `dumpbin /headers`. Для команды выше ожидается код машины `8664`.

Внешние редакторы не нужны для базовых проверок. Включай их отдельно флагами из [TESTING.md](TESTING.md).

## Кросс-сборка на Apple Silicon

Используется изолированное дерево сборки. Скрипт подготовки загружает зависимости, сверяет хеши, применяет адаптацию MinGW в рабочей копии JUCE и вызывает кросс-сборку. Понадобятся Bash, curl, Git, tar и shasum. Подготовка рассчитана на macOS с BSD sed. JUCE официально не поддерживает эту конфигурацию MinGW.

```bash
bash tools/prepare-cross.sh "$PWD/build-cross"
```

Для повторной сборки с уже подготовленными зависимостями и создания архивов из корня репозитория выполни

```bash
bash tools/cross-build.sh "$PWD/build-cross"
python3 tools/release.py "$PWD/build-cross" "$PWD/dist" --setup
```

Флаг `--setup` добавляет к двум ZIP автономный EXE. Скрипт формирует ресурсы в `build-cross/setup`, компилирует `tools/Setup.cpp` для x86_64 и сверяет содержимое каждого встроенного файла с данными комплекта. Версия установщика берётся из CMakeLists.txt. Для этого пути нужен однофайловый VST3. Цели установщика в проекте Visual Studio пока нет. Сборка не подписывается автоматически.

Начиная с 0.5.0 процессор и панель собираются также в диагностическом хосте. При ручной пересборке запускай `tools/build-plugin` до `tools/build-check`. На Mac только подготавливают файлы. Плагин и тесты запускают в интерактивной Windows 11. [Проверка покрытия](TESTING.md#покрытие-в-windows) использует отдельный исполняемый файл.

### Исходники из GitHub Releases

В разделе [Releases](https://github.com/F77-code/VIRGIL/releases) выбери `VIRGIL-<версия>-Source.zip` нужной версии. В нём есть код проекта, скрипты, модули JUCE для этой сборки и исходники ARA API и ARA Library. Стандартные архивы GitHub **Source code** содержат только файлы репозитория.

Для кросс-сборки из распакованного комплекта на macOS с Apple Silicon открой корень архива. Каталог `build-cross` уже содержит модули JUCE с тремя исправлениями для MinGW и каталоги ARA. Список изменений приведён в `build-cross/JUCE-8.0.12/VIRGIL-CHANGES.txt`. Команды ниже добавляют компилятор и запускают сборку.

```bash
curl -L --fail https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-macos-universal.tar.xz -o build-cross/llvm.tar.xz
echo 'b4351e7d29b9b0a706802a29e9006b0c617e06608d8d781d521d463c783bf46c  build-cross/llvm.tar.xz' | shasum -c - -a 256 &&
  mkdir -p build-cross/llvm &&
  tar xf build-cross/llvm.tar.xz -C build-cross/llvm --strip-components=1 &&
  bash tools/cross-build.sh "$PWD/build-cross"
```

Для варианта MSVC скачай полные зависимости по инструкции в начале страницы.

### Результаты сборки

- `dist/VIRGIL-0.9.0-Setup.exe` содержит VST3, программу меню, контроллер, инструкцию и лицензии. Для [испытаний](TESTING.md#установщик-windows) скопируй только EXE в отдельную папку Windows.

- `build-cross/package/` содержит модуль и диагностику для запуска на тестовом стенде. В эту папку и в оба архива входит `VIRGIL.exe`, который собирает `tools/build-import.sh` при запуске `tools/build-check`.
- Установочный архив в `dist/` с суффиксом `-RU.zip` содержит VST3, текстовую инструкцию, контрольную сумму, лицензии и ссылку на исходники.
- Диагностический архив в `dist/` с суффиксом `-Tests.zip` содержит тот же VST3, VIRGIL-Check.exe, инструкцию для тестов, контрольные суммы и уведомления.
- `build-cross/VIRGIL.map` хранится отдельно от публичных файлов. Сохраняй карту с хешем DLL для [разбора сбоев](CRASH-031.md).

Версия задаётся в строке `project(Virgil VERSION ...)` файла CMakeLists.txt. Перед упаковкой обнови номер версии и порядок установки в [текстовой инструкции](docs/Guide-RU.txt). Скрипт упаковки проверяет заголовок PE, архитектуру модуля и версию плагина. Архивы распространяются отдельно от Git.

## Локальный репозиторий

Основная ветка — `main`. Исходники зависимостей, записи, проекты DAW, двоичные сборки и отчёты об ошибках не хранятся в Git. VIRGIL распространяется по [AGPL-3.0-only](LICENSE). При выпуске новой версии приложи соответствующие исходники, инструкции сборки и уведомления о лицензиях зависимостей.

## Оформление GitHub Releases

В заголовке оставь номер версии из CMakeLists.txt, например `0.4.1`. Для тега добавь префикс `v`, например `v0.4.1`. Тестовую сборку отметь как **Pre-release**.

1. Скопируй [шаблон описания](docs/RELEASE_TEMPLATE.md) в черновик релиза. Заполни поля в фигурных скобках и удали пустые разделы.
2. Для каждой опубликованной платформы добавь отдельный подраздел с прямой ссылкой на установочный архив, размером, требованиями и шагами установки. В Assets задай понятную подпись, например «VIRGIL 0.4.1 для Windows · ZIP».
3. Сначала перечисли общие изменения. Отдельно укажи изменения для конкретной платформы, если они есть. Предупреждения о совместимости помести рядом с инструкцией по установке.
4. Приложи соответствующие исходники и укажи ссылку на сравнение двух существующих тегов. Для первого релиза укажи CHANGELOG.md из его тега.
5. Сверь SHA-256 файлов с полем `digest` в GitHub. После публикации проверь скачивание по прямым ссылкам без входа в аккаунт.
