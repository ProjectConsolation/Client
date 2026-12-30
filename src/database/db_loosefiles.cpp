// After filesystem.cpp of the Client mod.

#include "db_loosefiles.h"

#include <qcommon/com_base.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace qos
{

static const std::vector<std::filesystem::path> &LooseFolders()
{
    static const std::vector<std::filesystem::path> folders = [] {
        const std::filesystem::path game = base::GameFolder();
        return std::vector<std::filesystem::path>{ game / "userraw", game / "raw", game / "consolation" / "menu",
            game / "consolation", game };
    }();
    return folders;
}

bool DB_ReadLooseFile(const std::string &name, std::string *text)
{
    if (name.empty() || name.find("..") != std::string::npos || name.find(':') != std::string::npos)
        return false;
    for (const std::filesystem::path &folder : LooseFolders())
    {
        std::error_code error;
        const std::filesystem::path path = folder / name;
        if (!std::filesystem::is_regular_file(path, error))
            continue;
        std::ifstream file(path, std::ios::binary);
        if (!file)
            continue;
        text->assign(std::istreambuf_iterator<char>(file), {});
        return true;
    }
    return false;
}

std::vector<std::string> DB_FindLooseFiles(const std::string &folder, const std::string &extension)
{
    std::vector<std::string> names;
    for (const std::filesystem::path &root : LooseFolders())
    {
        std::error_code error;
        std::vector<std::string> found;
        for (const auto &entry : std::filesystem::directory_iterator(root / folder, error))
            if (entry.is_regular_file(error) && _stricmp(entry.path().extension().string().c_str(), extension.c_str()) == 0)
                found.push_back(folder + "/" + entry.path().stem().string());
        std::sort(found.begin(), found.end());
        for (std::string &name : found)
            if (std::none_of(names.begin(), names.end(), [&](const std::string &other) { return !_stricmp(other.c_str(), name.c_str()); }))
                names.push_back(std::move(name));
    }
    return names;
}

} // namespace qos
