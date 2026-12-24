#include "GuiApp.hpp"
#import <Cocoa/Cocoa.h>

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

#import <Metal/Metal.h>
#include "../network/Science.hpp"

ImTextureID CameraTexture(const solar::File* file)
{
    using namespace solar;
    static id<MTLTexture> texture;
    static std::string hash;
    if (!file || !CameraImage(file->bytes))
    {
        texture = nil;
        hash.clear();
        return 0;
    }
    if (!texture || hash != file->hash)
    {
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                       width:CameraWidth
                                                                      height:CameraHeight
                                                                   mipmapped:NO];
        texture = [MTLCreateSystemDefaultDevice() newTextureWithDescriptor:desc];
        if (!texture) return 0;
        unsigned char rgba[CameraHeight * CameraWidth][4];
        auto rgb = file->bytes.data() + CameraHeader.size();
        for (auto& pixel : rgba)
        {
            memcpy(pixel, rgb, 3);
            pixel[3] = 255;
            rgb += 3;
        }
        [texture replaceRegion:MTLRegionMake2D(0, 0, CameraWidth, CameraHeight)
                   mipmapLevel:0
                     withBytes:rgba
                   bytesPerRow:CameraWidth * 4];
        hash = file->hash;
    }
    return (ImTextureID)(uintptr_t)(__bridge void*)texture;
}
