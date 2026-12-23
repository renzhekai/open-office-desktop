#include "system_fonts.h"

#include <QHash>
#include <QMutex>
#include <QVector>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwrite.h>
#include <wrl/client.h>
#endif

namespace openoffice {
namespace {

QString fontKey(QString name)
{
    return name.simplified().remove(' ').toCaseFolded();
}

int distance(const QString& a, const QString& b)
{
    QVector<int> row(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j) row[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        int prev = row[0];
        row[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int saved = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, prev + (a[i - 1] != b[j - 1])});
            prev = saved;
        }
    }
    return row.last();
}

struct SystemFamilyIndex {
    struct Family { QString english, local; };
    QHash<QString, Family> aliases;
#ifdef Q_OS_WIN
    Microsoft::WRL::ComPtr<IDWriteFactory> factory;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;

    void refresh()
    {
        using Microsoft::WRL::ComPtr;
        if (!factory && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                   reinterpret_cast<IUnknown**>(factory.GetAddressOf())))) return;
        ComPtr<IDWriteFontCollection> current;
        if (FAILED(factory->GetSystemFontCollection(&current, TRUE)) || current.Get() == collection.Get()) return;
        aliases.clear();
        collection = current;
        for (UINT32 i = 0; i < current->GetFontFamilyCount(); ++i) {
            ComPtr<IDWriteFontFamily> family;
            ComPtr<IDWriteLocalizedStrings> names;
            if (FAILED(current->GetFontFamily(i, &family)) || FAILED(family->GetFamilyNames(&names))) continue;
            UINT32 en = 0;
            BOOL found = FALSE;
            const bool hasEnglish = SUCCEEDED(names->FindLocaleName(L"en-us", &en, &found)) && found;
            QString english;
            QStringList local;
            for (UINT32 j = 0; j < names->GetCount(); ++j) {
                UINT32 length = 0;
                if (FAILED(names->GetStringLength(j, &length)) || !length) continue;
                std::wstring buffer(length + 1, L'\0');
                if (FAILED(names->GetString(j, buffer.data(), length + 1))) continue;
                const auto name = QString::fromWCharArray(buffer.data(), length);
                if (hasEnglish && j == en) english = name;
                local.append(name);
            }
            for (const auto& name : local)
                aliases.insert(fontKey(name), Family{english.isEmpty() ? name : english, name});
        }
    }
#else
    void refresh() {}
#endif
};

} // namespace

FontResolution resolveSystemFont(const QString& requested)
{
    static QMutex mutex;
    static SystemFamilyIndex index;
    QMutexLocker lock(&mutex);
    index.refresh();
    const auto key = fontKey(requested);
    const auto match = index.aliases.constFind(key);
    if (match != index.aliases.cend()) return {true, match->english, match->local, {}};

    QHash<QString, std::pair<int, QString>> closest;
    for (auto it = index.aliases.cbegin(); it != index.aliases.cend(); ++it) {
        const auto candidate = std::make_pair(distance(key, it.key()), it->local);
        if (!closest.contains(it->english) || candidate < closest.value(it->english))
            closest.insert(it->english, candidate);
    }
    auto ranked = closest.values();
    std::sort(ranked.begin(), ranked.end());
    FontResolution result;
    for (const auto& suggestion : ranked) {
        if (result.suggestions.size() == 5) break;
        result.suggestions << suggestion.second;
    }
    return result;
}

} // namespace openoffice
