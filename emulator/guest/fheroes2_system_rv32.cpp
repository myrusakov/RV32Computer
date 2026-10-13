#include "filesystem.h"
#include "system.h"

#include <string>
#include <string_view>
#include <vector>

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

bool isPathSeparator(const char character)
{
    return character == '/' || character == '\\';
}

void appendPathComponent(std::string& path, const std::string_view component)
{
    if (!path.empty() && !isPathSeparator(path.back()))
    {
        path.push_back('/');
    }
    path.append(component);
}

bool findEntry(const std::string& directoryPath, const std::string_view name, Rv32DirectoryEntry& result)
{
    Rv32Directory directory{};
    if (rv32_filesystem_open_directory(directoryPath.c_str(), &directory) != 0)
    {
        return false;
    }

    Rv32DirectoryEntry entry{};
    while (rv32_filesystem_read_directory(&directory, &entry) > 0)
    {
        if (equalsCaseInsensitive(entry.name, name) || equalsCaseInsensitive(entry.shortName, name))
        {
            result = entry;
            return true;
        }
    }
    return false;
}

bool resolvePath(const std::string_view path, std::string& correctedPath, bool& isDirectory)
{
    correctedPath.clear();
    isDirectory = false;
    if (path.empty())
    {
        return false;
    }

    std::size_t position = 0U;
    const bool isAbsolute = isPathSeparator(path.front());
    while (position < path.size() && isPathSeparator(path[position]))
    {
        ++position;
    }

    if (position == path.size())
    {
        correctedPath = isAbsolute ? "/" : ".";
        isDirectory = true;
        return true;
    }

    correctedPath = isAbsolute ? "/" : "";
    std::string directoryPath = "/";
    for (;;)
    {
        const std::size_t componentBegin = position;
        while (position < path.size() && !isPathSeparator(path[position]))
        {
            ++position;
        }
        const std::string_view component = path.substr(componentBegin, position - componentBegin);
        while (position < path.size() && isPathSeparator(path[position]))
        {
            ++position;
        }

        if (component == ".")
        {
            if (position == path.size())
            {
                if (correctedPath.empty())
                {
                    correctedPath = ".";
                }
                isDirectory = true;
                return true;
            }
            continue;
        }
        if (component == "..")
        {
            return false;
        }

        Rv32DirectoryEntry entry{};
        if (!findEntry(directoryPath, component, entry))
        {
            correctedPath.clear();
            return false;
        }

        appendPathComponent(correctedPath, entry.name);
        if (position == path.size())
        {
            isDirectory = entry.isDirectory != 0U;
            return true;
        }
        if (entry.isDirectory == 0U)
        {
            correctedPath.clear();
            return false;
        }

        appendPathComponent(directoryPath, entry.name);
    }
}
} // namespace

bool System::isHandheldDevice()
{
    return false;
}

void System::appendOSSpecificDirectories(std::vector<std::string>&) {}

std::string System::GetConfigDirectory(const std::string_view)
{
    return "/";
}

std::string System::GetDataDirectory(const std::string_view)
{
    return "/";
}

std::string System::GetParentDirectory(std::string_view path)
{
    while (path.size() > 1U && isPathSeparator(path.back()))
    {
        path.remove_suffix(1U);
    }

    const std::size_t separator = path.find_last_of("/\\");
    if (separator == std::string_view::npos)
    {
        return {};
    }
    if (separator == 0U)
    {
        return "/";
    }
    return std::string(path.substr(0U, separator));
}

std::string System::concatPath(const std::string_view left, const std::string_view right)
{
    if (left.empty())
    {
        return std::string(right);
    }
    if (right.empty())
    {
        return std::string(left);
    }

    std::string result(left);
    if (!isPathSeparator(result.back()) && !isPathSeparator(right.front()))
    {
        result.push_back('/');
    }
    else if (isPathSeparator(result.back()) && isPathSeparator(right.front()))
    {
        result.pop_back();
    }
    result.append(right);
    return result;
}

bool System::IsFile(const std::string_view path)
{
    if (path.empty())
    {
        return false;
    }
    const std::string nullTerminatedPath(path);
    return rv32_filesystem_is_file(nullTerminatedPath.c_str()) != 0;
}

bool System::IsDirectory(const std::string_view path)
{
    if (path.empty())
    {
        return false;
    }
    const std::string nullTerminatedPath(path);
    return rv32_filesystem_is_directory(nullTerminatedPath.c_str()) != 0;
}

bool System::GetCaseInsensitivePath(const std::string_view path, std::string& correctedPath)
{
    bool isDirectory = false;
    return resolvePath(path, correctedPath, isDirectory);
}
