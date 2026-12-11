#include "GuiApp.hpp"
#import <Cocoa/Cocoa.h>
#include <mach-o/dyld.h>

std::filesystem::path KernelFolder()
{
    NSString* path=[[NSBundle mainBundle] pathForResource:@"kernels" ofType:nil];
    if (path) return path.fileSystemRepresentation;
    std::uint32_t size=0;
    _NSGetExecutablePath(nullptr,&size);
    std::string executable(size,'\0');
    if (_NSGetExecutablePath(executable.data(),&size)) throw std::runtime_error("Не найден исполняемый файл");
    return std::filesystem::canonical(executable.c_str()).parent_path().parent_path()/"data"/"kernels";
}

std::optional<std::filesystem::path> ImportPath()
{
    NSOpenPanel* panel=[NSOpenPanel openPanel];
    panel.title=@"Импорт файла на станцию";
    panel.canChooseDirectories=NO;
    panel.allowsMultipleSelection=NO;
    if ([panel runModal]!=NSModalResponseOK || !panel.URL.fileSystemRepresentation) return {};
    return std::filesystem::path(panel.URL.fileSystemRepresentation);
}

std::optional<std::filesystem::path> ExportPath(const std::string& name)
{
    NSSavePanel* panel=[NSSavePanel savePanel];
    panel.title=@"Сохранить файл станции";
    panel.nameFieldStringValue=[NSString stringWithUTF8String:name.c_str()];
    if ([panel runModal]!=NSModalResponseOK || !panel.URL.fileSystemRepresentation) return {};
    return std::filesystem::path(panel.URL.fileSystemRepresentation);
}
