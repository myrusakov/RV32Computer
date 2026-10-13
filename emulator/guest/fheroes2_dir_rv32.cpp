#include "dir.h"
#include "filesystem.h"

#include <string>
#include <string_view>
#include <utility>

namespace
{
char uppercaseAscii(const char character)
{
    if (character >= 'a' && character <= 'z')
    {
        return static_cast<char>(character - ('a' - 'A'));
    }
    return character;
}

bool equalsCaseInsensitive(const std::string_view left, const std::string_view right)
{
    if (left.size() != right.size())
    {
        return false;
    }
    for (std::size_t i = 0U; i < left.size(); ++i)
    {
        if (uppercaseAscii(left[i]) != uppercaseAscii(right[i]))
        {
            return false;
        }
    }
    return true;
}

bool hasSuffixCaseInsensitive(const std::string_view name, const std::string_view suffix)
{
    return suffix.empty() ||
           (name.size() >= suffix.size() && equalsCaseInsensitive(name.substr(name.size() - suffix.size()), suffix));
}

std::string joinPath(const std::string_view directory, const std::string_view name)
{
    if (directory.empty() || directory == ".")
    {
        return std::string(name);
    }

    std::string path(directory);
    if (path.back() != '/' && path.back() != '\\')
    {
        path.push_back('/');
    }
    path.append(name);
    return path;
}
} // namespace

void ListFiles::Append(ListFiles&& files)
{
    for (std::string& file : files)
    {
        emplace_back(std::move(file));
    }
}

void ListFiles::ReadDir(const std::string& path, const std::string& filter)
{
    Rv32Directory directory{};
    if (rv32_filesystem_open_directory(path.c_str(), &directory) != 0)
    {
        return;
    }

    Rv32DirectoryEntry entry{};
    while (rv32_filesystem_read_directory(&directory, &entry) > 0)
    {
        if (entry.isDirectory != 0U || !hasSuffixCaseInsensitive(entry.name, filter))
        {
            continue;
        }
        emplace_back(joinPath(path, entry.name));
    }
}

void ListFiles::FindFileInDir(const std::string_view path, const std::string_view fileName)
{
    Rv32Directory directory{};
    const std::string directoryPath(path);
    if (rv32_filesystem_open_directory(directoryPath.c_str(), &directory) != 0)
    {
        return;
    }

    Rv32DirectoryEntry entry{};
    while (rv32_filesystem_read_directory(&directory, &entry) > 0)
    {
        if (entry.isDirectory == 0U &&
            (equalsCaseInsensitive(entry.name, fileName) || equalsCaseInsensitive(entry.shortName, fileName)))
        {
            emplace_back(joinPath(path, entry.name));
            return;
        }
    }
}

bool ListFiles::IsEmpty(const std::string& path, const std::string& filter)
{
    ListFiles files;
    files.ReadDir(path, filter);
    return files.empty();
}
