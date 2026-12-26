#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cstdint>
#include <algorithm>//Для медианы
#include <chrono>
#include <iomanip>
#include <filesystem>
#include <random>
#include <numeric>   // для iota (режим --compare)

using namespace std;
namespace fs = std::filesystem;

using Clock = chrono::steady_clock;//время не системное

#pragma pack(push, 1)//отключаем выравнивание, чтобы картинка не съехала
struct BMPFileHeader 
{
    uint16_t bfType; 
    uint32_t bfSize;
    uint16_t bfReserved1;
    uint16_t bfReserved2;
    uint32_t bfOffBits;
};

struct BMPInfoHeader 
{
    uint32_t biSize; //размер заголовка
    int32_t  biWidth; //ширина
    int32_t  biHeight; //высота
    uint16_t biPlanes;  //сколько плоскости
    uint16_t biBitCount; //бит на пиксель
    uint32_t biCompression; //способ сжатия
    uint32_t biSizeImage; //размер пикселя
    int32_t  biXPelsPerMeter; 
    int32_t  biYPelsPerMeter;
    uint32_t biClrUsed; //число цветов палитры
    uint32_t biClrImportant; //число важных цветов
};
#pragma pack(pop)

struct Pixel 
{
    uint8_t b, g, r; //основные цвета синий зелёный красный
};

//Глобальные настройки
bool doAnimation = false;
bool doCompare   = false;   //режим сравнения с библиотечной сортировкой
int frameCounter = 0;
int stepCounter = 0; //счётчик операций сортировки
int stepsPerFrame = 500; //ограничитель для счётчика чтобы записать новый bmp файл для анимации
string animDir = "frames";//папка для кадров
BMPFileHeader g_fileHeader{};
BMPInfoHeader g_infoHeader{};

// ЧТЕНИЕ BMP с проверкой на соблюдения правил ввода
bool readBMP(const string& filename, vector<Pixel>& pixels, string& err) 
{
    ifstream file(filename, ios::binary);
    if (!file) { err = "не удалось открыть файл"; return false; }

    file.seekg(0, ios::end);//перенести курсор для чтения на конец файла
    streamoff fileSize = file.tellg();//сообщаем позицию курсора
    file.seekg(0, ios::beg);//возвращаем курсор в начало
    if (fileSize < (streamoff)(sizeof(BMPFileHeader) + sizeof(BMPInfoHeader))) 
    {
        err = "файл слишком мал для BMP";
        return false;
    }

    if (!file.read(reinterpret_cast<char*>(&g_fileHeader), sizeof(g_fileHeader))) 
    {
        err = "не удалось прочитать заголовок файла";
        return false;
    }
    if (g_fileHeader.bfType != 0x4D42) 
    {
        err = "неверная сигнатура (не BM)";
        return false;
    }

    if (!file.read(reinterpret_cast<char*>(&g_infoHeader), sizeof(g_infoHeader))) 
    {
        err = "не удалось прочитать информационный заголовок";
        return false;
    }
    if (g_infoHeader.biSize < 40) 
    {
        err = "неподдерживаемый размер информационного заголовка";
        return false;
    }
    if (g_infoHeader.biBitCount != 24) 
    {
        err = "поддерживается только 24 бита на пиксель";
        return false;
    }
    if (g_infoHeader.biCompression != 0) 
    {
        err = "сжатие не поддерживается (biCompression != 0)";
        return false;
    }
    if (g_infoHeader.biWidth <= 0) 
    {
        err = "некорректная ширина изображения";
        return false;
    }
    if (g_infoHeader.biHeight == 0) 
    {
        err = "некорректная высота изображения";
        return false;
    }
    if (g_fileHeader.bfOffBits < 54 || g_fileHeader.bfOffBits >= (uint32_t)fileSize) 
    {
        err = "некорректное смещение пиксельных данных (bfOffBits)";
        return false;
    }

    int32_t width = g_infoHeader.biWidth;
    int32_t height = abs(g_infoHeader.biHeight);
    int rowSize = ((width * 3 + 3) / 4) * 4;//выравнивание строки

    long long totalPixels = (long long)width * height;
    if (totalPixels <= 0 || totalPixels > 200000000LL) 
    {
        err = "слишком большое изображение";
        return false;
    }

    long long needed = (long long)rowSize * height;
    if ((long long)g_fileHeader.bfOffBits + needed > (long long)fileSize) 
    {
        err = "файл усечён: пиксельных данных недостаточно";
        return false;
    }

    file.seekg(g_fileHeader.bfOffBits, ios::beg);
    if (!file) { err = "не удалось перейти к пиксельным данным"; return false; }

    pixels.resize((size_t)totalPixels);//выделение памяти под массив пикселей нужного размера.
    vector<char> rowBuffer(rowSize);//выделение буфера под одну строку пиксельных данных
    for (int32_t y = 0; y < height; y++) 
    {
        if (!file.read(rowBuffer.data(), rowSize)) {
            err = "файл усечён при чтении строки пикселей";
            return false;
        }
        for (int32_t x = 0; x < width; x++) 
        {
            int offset = x * 3;//смещаем в буфер
            pixels[(size_t)y * width + x] = 
            {
                (uint8_t)rowBuffer[offset],
                (uint8_t)rowBuffer[offset + 1],
                (uint8_t)rowBuffer[offset + 2]
            };
        }
    }
    return true;
}

bool writeBMP(const string& filename, const vector<Pixel>& pixels, string& err) 
{
    ofstream file(filename, ios::binary);
    if (!file) { err = "не удалось открыть файл для записи"; return false; }

    int32_t width = g_infoHeader.biWidth;
    int32_t height = abs(g_infoHeader.biHeight);
    int rowSize = ((width * 3 + 3) / 4) * 4;

    file.write(reinterpret_cast<const char*>(&g_fileHeader), sizeof(g_fileHeader));
    file.write(reinterpret_cast<const char*>(&g_infoHeader), sizeof(g_infoHeader));

    if (g_infoHeader.biSize > sizeof(BMPInfoHeader)) 
    {
        vector<char> extra(g_infoHeader.biSize - sizeof(BMPInfoHeader), 0);
        file.write(extra.data(), extra.size());
    }
    file.seekp(g_fileHeader.bfOffBits, ios::beg);

    vector<char> rowBuffer(rowSize, 0);
    for (int32_t y = 0; y < height; ++y) 
    {
        for (int32_t x = 0; x < width; ++x) 
        {
            const Pixel& p = pixels[(size_t)y * width + x];
            rowBuffer[x * 3]     = p.b;
            rowBuffer[x * 3 + 1] = p.g;
            rowBuffer[x * 3 + 2] = p.r;
        }
        file.write(rowBuffer.data(), rowSize);
    }
    if (!file) { err = "ошибка записи BMP"; return false; }
    return true;
}


// АНИМАЦИЯ

void saveFrame(const vector<Pixel>& pixels) 
{
    if (!doAnimation) return;
    if (frameCounter % 10 == 0) 
    {
        string filename = animDir + "/frame_" + to_string(frameCounter / 10) + ".bmp";
        string e;
        writeBMP(filename, pixels, e);
    }
    frameCounter++;
}

inline void animStep(const vector<Pixel>& pixels) 
{
    if (!doAnimation) return;
    ++stepCounter;
    if (stepCounter >= stepsPerFrame) {
        saveFrame(pixels);
        stepCounter = 0;
    }
}


// СОРТИРОВКА СЛИЯНИЕМ (рекурсивная, устойчивая)

void mergeSortRecursive(vector<int>& keys, vector<Pixel>& pixels, int left, int right)
{
    if (left >= right) return;

    int mid = left + (right - left) / 2;
    mergeSortRecursive(keys, pixels, left, mid);
    mergeSortRecursive(keys, pixels, mid + 1, right);

    int leftSize = mid - left + 1;
    vector<int>   leftKeys(leftSize);
    vector<Pixel> leftPixels(leftSize);
    for (int t = 0; t < leftSize; ++t) 
    {
        leftKeys[t]   = keys[left + t];
        leftPixels[t] = pixels[left + t];
    }

    int li = 0, ri = mid + 1, k = left;
    while (li < leftSize && ri <= right) 
    {
        // <= гарантирует УСТОЙЧИВОСТЬ: при равенстве берём из левой половины
        if (leftKeys[li] <= keys[ri]) 
        {
            keys[k]   = leftKeys[li];
            pixels[k] = leftPixels[li];
            ++li;
        } else 
        {
            keys[k]   = keys[ri];
            pixels[k] = pixels[ri];
            ++ri;
        }
        ++k;
        animStep(pixels);
    }
    while (li < leftSize) 
    {
        keys[k]   = leftKeys[li];
        pixels[k] = leftPixels[li];
        ++li; ++k;
        animStep(pixels);
    }
    // правая половина уже на месте
}

void mySort(vector<int>& keys, vector<Pixel>& pixels) 
{
    if (keys.size() != pixels.size() || keys.empty()) return;
    mergeSortRecursive(keys, pixels, 0, (int)keys.size() - 1);
}


// СРАВНЕНИЕ С БИБЛИОТЕЧНЫМИ СОРТИРОВКАМИ (повышенный уровень)
// Библиотечные сортировки используются ТОЛЬКО для самопроверки,
// не как замена собственной реализации.

void compareWithLibrary(const vector<int>& keysOrig,
                        const vector<Pixel>& pixelsOrig)
{
    if (keysOrig.empty()) {
        cout << "Нет данных для сравнения\n";
        return;
    }

    // --- 1. Моя сортировка (слиянием, устойчивая) ---
    vector<int>   myKeys   = keysOrig;
    vector<Pixel> myPixels = pixelsOrig;
    auto t0 = Clock::now();
    mySort(myKeys, myPixels);
    auto t1 = Clock::now();
    double myMs = chrono::duration<double, milli>(t1 - t0).count();

    // --- 2. std::stable_sort (эталон по устойчивости) ---
    vector<size_t> idx(keysOrig.size());
    iota(idx.begin(), idx.end(), 0);

    auto s0 = Clock::now();
    stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
        return keysOrig[a] < keysOrig[b];
    });
    auto s1 = Clock::now();
    double stableMs = chrono::duration<double, milli>(s1 - s0).count();

    vector<int>   libStableKeys(keysOrig.size());
    vector<Pixel> libStablePixels(pixelsOrig.size());
    for (size_t i = 0; i < idx.size(); ++i) {
        libStableKeys[i]   = keysOrig[idx[i]];
        libStablePixels[i] = pixelsOrig[idx[i]];
    }

    // --- 3. std::sort (неустойчивая, для демонстрации разницы) ---
    iota(idx.begin(), idx.end(), 0);

    auto u0 = Clock::now();
    sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
        return keysOrig[a] < keysOrig[b];
    });
    auto u1 = Clock::now();
    double sortMs = chrono::duration<double, milli>(u1 - u0).count();

    vector<int>   libSortKeys(keysOrig.size());
    vector<Pixel> libSortPixels(pixelsOrig.size());
    for (size_t i = 0; i < idx.size(); ++i) {
        libSortKeys[i]   = keysOrig[idx[i]];
        libSortPixels[i] = pixelsOrig[idx[i]];
    }

    // --- 4. Сравнение ---
    auto keysEqual = [](const vector<int>& a, const vector<int>& b) {
        return a == b;
    };
    auto pixelsEqual = [](const vector<Pixel>& a, const vector<Pixel>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i].b != b[i].b || a[i].g != b[i].g || a[i].r != b[i].r)
                return false;
        }
        return true;
    };

    bool keysWithStable   = keysEqual(myKeys, libStableKeys);
    bool pixelsWithStable = pixelsEqual(myPixels, libStablePixels);
    bool keysWithSort     = keysEqual(myKeys, libSortKeys);
    bool pixelsWithSort   = pixelsEqual(myPixels, libSortPixels);

    cout << "\n=== Сравнение с библиотечными сортировками ===\n";
    cout << fixed << setprecision(3);
    cout << "  Моя сортировка (слиянием): " << myMs     << " мс\n";
    cout << "  std::stable_sort:          " << stableMs << " мс\n";
    cout << "  std::sort:                 " << sortMs   << " мс\n";

    cout << "\nСравнение с std::stable_sort:\n";
    cout << "  ключи:   " << (keysWithStable   ? "СОВПАДАЮТ" : "РАЗЛИЧАЮТСЯ") << "\n";
    cout << "  пиксели: " << (pixelsWithStable ? "СОВПАДАЮТ (побайтово)"
                                                : "РАЗЛИЧАЮТСЯ") << "\n";

    cout << "\nСравнение с std::sort:\n";
    cout << "  ключи:   " << (keysWithSort   ? "СОВПАДАЮТ" : "РАЗЛИЧАЮТСЯ") << "\n";
    cout << "  пиксели: " << (pixelsWithSort ? "СОВПАДАЮТ"
                                             : "РАЗЛИЧАЮТСЯ") << "\n";

    if (pixelsWithStable) {
        cout << "\nВывод: результат моей сортировки слиянием побайтово совпал\n"
             << "с std::stable_sort — свойство устойчивости подтверждено.\n";
    } else if (keysWithStable && !pixelsWithStable) {
        cout << "\nВывод: ключи совпадают, но пиксели внутри групп с одинаковыми\n"
             << "ключами различаются — нарушена устойчивость.\n";
    } else {
        cout << "\nВывод: расхождение даже по ключам — ошибка в сортировке.\n";
        for (size_t i = 0; i < myKeys.size(); ++i) {
            if (myKeys[i] != libStableKeys[i]) {
                cout << "  Первое расхождение на позиции " << i
                     << ": моё=" << myKeys[i]
                     << ", эталон=" << libStableKeys[i] << "\n";
                break;
            }
        }
    }

    if (!pixelsWithSort) {
        cout << "\nПримечание: std::sort (неустойчивая) даёт другой порядок внутри\n"
             << "групп равных ключей — это ожидаемо и демонстрирует разницу\n"
             << "между устойчивой и неустойчивой сортировками.\n";
    } else {
        cout << "\nПримечание: на данном входе std::sort случайно совпал с эталоном\n"
             << "(неустойчивость не проявилась).\n";
    }
}


// ГЕНЕРАТОР ВХОДОВ (фиксированный сид, 6 размеров удвоением)

void generateInputs(const string& dir, uint32_t seed) 
{
    fs::create_directories(dir);
    mt19937 rng(seed);

    // 6 точек: ~250k, 500k, 1M, 2M, 4M, 8M пикселей
    vector<pair<int,int>> sizes = {
        {500,  500},   // 250 000
        {707,  707},   // ~500 000
        {1000, 1000},  // 1 000 000
        {1414, 1414},  // ~2 000 000
        {2000, 2000},  // 4 000 000
        {2828, 2828}   // ~8 000 000
    };

    cout << "Генерация входов, сид = " << seed << "\n";

    for (size_t i = 0; i < sizes.size(); ++i) 
    {
        int w = sizes[i].first;
        int h = sizes[i].second;
        int n = w * h;
        int rowSize = ((w * 3 + 3) / 4) * 4;

        string bmpPath  = dir + "/img_"  + to_string(i) + ".bmp";
        string keysPath = dir + "/keys_" + to_string(i) + ".txt";

        BMPFileHeader fh{};
        fh.bfType = 0x4D42;
        fh.bfSize = (uint32_t)(54 + (long long)rowSize * h);
        fh.bfOffBits = 54;
        BMPInfoHeader ih{};
        ih.biSize = 40; ih.biWidth = w; ih.biHeight = h;
        ih.biPlanes = 1; ih.biBitCount = 24;
        ih.biSizeImage = (uint32_t)((long long)rowSize * h);

        ofstream bf(bmpPath, ios::binary);
        bf.write(reinterpret_cast<char*>(&fh), sizeof(fh));
        bf.write(reinterpret_cast<char*>(&ih), sizeof(ih));
        vector<char> row(rowSize, 0);
        for (int y = 0; y < h; ++y) 
        {
            for (int x = 0; x < w; ++x) 
            {
                row[x*3]   = (char)(rng() & 0xFF);
                row[x*3+1] = (char)(rng() & 0xFF);
                row[x*3+2] = (char)(rng() & 0xFF);
            }
            bf.write(row.data(), rowSize);
        }

        ofstream kf(keysPath);
        kf << n << "\n";
        for (int k = 0; k < n; ++k) 
        {
            kf << (int)(rng() % 100000) << "\n";  // повторы гарантированы
        }

        cout << "  n=" << n << " (" << w << "x" << h << ")\n";
    }
    cout << "Готово. Файлы в папке: " << dir << "\n";
}




int main(int argc, char** argv) 
{
    string bmpPath, keysPath, outPath, genInputsDir;
    int benchCount = 0;
    uint32_t seed = 12345;

    for (int i = 1; i < argc; ++i) 
    {
        string arg = argv[i];
        if (arg == "--bmp" && i + 1 < argc) bmpPath = argv[++i];
        else if (arg == "--keys" && i + 1 < argc) keysPath = argv[++i];
        else if (arg == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (arg == "--bench" && i + 1 < argc) benchCount = stoi(argv[++i]);
        else if (arg == "--compare") doCompare = true;
        else if (arg == "--gen-inputs" && i + 1 < argc) genInputsDir = argv[++i];
        else if (arg == "--seed" && i + 1 < argc) seed = (uint32_t)stoul(argv[++i]);
        else if (arg == "--anim") 
        {
            doAnimation = true;
            if (i + 1 < argc && argv[i+1][0] != '-') 
            {
                stepsPerFrame = stoi(argv[++i]);
            }
        }
    }

    if (!genInputsDir.empty())
     {
        generateInputs(genInputsDir, seed);
        return 0;
    }

    if (bmpPath.empty() || keysPath.empty() || outPath.empty()) 
    {
        cerr << "Использование:\n"
             << "  restoredFull.exe --bmp <in.bmp> --keys <in.txt> --out <out.bmp> [--bench N] [--anim steps]\n"
             << "  restoredFull.exe --bmp <in.bmp> --keys <in.txt> --out <out.bmp> --compare\n"
             << "  restoredFull.exe --gen-inputs <dir> [--seed N]\n";
        return 1;
    }

    //Чтение BMP 
    vector<Pixel> pixels;
    string err;
    auto t0 = Clock::now();
    if (!readBMP(bmpPath, pixels, err)) 
    {
        cerr << "Ошибка чтения BMP: " << err << "\n";
        return 1;
    }
    auto t1 = Clock::now();
    double readMs = chrono::duration<double, milli>(t1 - t0).count();

    // Чтение ключей
    auto tk0 = Clock::now();
    ifstream keysFile(keysPath);
    if (!keysFile)
     {
        cerr << "Ошибка: не удалось открыть файл ключей\n";
        return 1;
    }
    long long n = 0;
    if (!(keysFile >> n) || n < 0) 
    {
        cerr << "Ошибка: не удалось прочитать количество ключей\n";
        return 1;
    }
    vector<int> keys((size_t)n);
    for (long long i = 0; i < n; ++i)
    {
        if (!(keysFile >> keys[(size_t)i])) 
        {
            cerr << "Ошибка: файл ключей короче, чем заявлено\n";
            return 1;
        }
    }
    auto tk1 = Clock::now();
    double keysReadMs = chrono::duration<double, milli>(tk1 - tk0).count();

    if (keys.size() != pixels.size()) 
    {
        cerr << "Ошибка: размеры не совпадают (ключей " << keys.size()<< ", пикселей " << pixels.size() << ")\n";
        return 1;
    }

    // РЕЖИМ СРАВНЕНИЯ С БИБЛИОТЕЧНОЙ СОРТИРОВКОЙ (повышенный уровень)
    if (doCompare)
    {
        bool animWas = doAnimation;
        doAnimation = false;             // не пишем кадры при сравнении
        compareWithLibrary(keys, pixels);
        doAnimation = animWas;
        // продолжаем обычную обработку: сортировка + запись BMP
    }

    if (doAnimation) 
    {
        if (fs::exists(animDir)) fs::remove_all(animDir);
        fs::create_directory(animDir);
        saveFrame(pixels);
        cout << "Анимация включена. Шагов на кадр: " << stepsPerFrame << "\n";
    }

    double sortMs = 0.0;

    if (benchCount > 0) 
    {
        bool animWasOn = doAnimation;
        doAnimation = false;

        //ПРОГРЕВ: 3 прогона, результаты отбрасываются
        volatile long long warmSink = 0;
        for (int w = 0; w < 3; ++w) 
        {
            vector<int>   tk = keys;
            vector<Pixel> tp = pixels;
            mySort(tk, tp);
            warmSink += tk.empty() ? 0 : (long long)tk[0];
            warmSink += tp.empty() ? 0 : (long long)tp[0].b;
        }

        //СЕРИЯ: не менее 7 прогонов
        vector<double> times;
        times.reserve(benchCount);
        volatile long long sink = 0;

        for (int i = 0; i < benchCount; ++i) 
        {
            vector<int>   testKeys   = keys;
            vector<Pixel> testPixels = pixels;

            auto s = Clock::now();
            mySort(testKeys, testPixels);
            auto e = Clock::now();

            times.push_back(chrono::duration<double, milli>(e - s).count());

            // защита от оптимизатора
            sink += testKeys.empty() ? 0 : (long long)testKeys[0];
            sink += testPixels.empty() ? 0 : (long long)testPixels[0].b;
        }

        // печать контрольной суммы — гарантия использования результата
        cout << "Контрольная сумма: " << (long long)sink << "\n";

        sort(times.begin(), times.end());
        double median = times[times.size() / 2];
        double mn = times.front(), mx = times.back();

        cout << fixed << setprecision(3);
        cout << "Медиана: " << median << " мс\n";
        cout << "Разброс (мин-макс): " << mn << " .. " << mx << " мс\n";

        doAnimation = animWasOn;
        mySort(keys, pixels);
        sortMs = median;
    } else 
    {
        auto s = Clock::now();
        mySort(keys, pixels);
        auto e = Clock::now();
        sortMs = chrono::duration<double, milli>(e - s).count();
        if (doAnimation) saveFrame(pixels);
    }

    //Запись BMP
    auto w0 = Clock::now();
    if (!writeBMP(outPath, pixels, err)) {
        cerr << "Ошибка записи BMP: " << err << "\n";
        return 1;
    }
    auto w1 = Clock::now();
    double writeMs = chrono::duration<double, milli>(w1 - w0).count();

    //Отдельный вывод времён 
    cout << fixed << setprecision(3);
    cout << "Время чтения BMP: " << readMs << " мс\n";
    cout << "Время чтения ключей: " << keysReadMs << " мс\n";
    cout << "Время сортировки: " << sortMs << " мс\n";
    cout << "Время записи BMP: " << writeMs << " мс\n";

    if (!doAnimation && benchCount == 0) cout << "Успех! Файл сохранен.\n";
    return 0;
}