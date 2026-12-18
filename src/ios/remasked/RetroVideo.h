#pragma once

#import <MetalKit/MetalKit.h>
#include <libretro_vulkan.h>
#include <mutex>

class RetroVideo {
public:
    bool start(const retro_hw_render_context_negotiation_interface_vulkan& negotiation);
    void waitIdle();
    void stop();
    struct PresentTiming {
        double vulkanWaitMs = 0;
        double drawableWaitMs = 0;
        double metalWaitMs = 0;
    };
    bool present(MTKView* phone, MTKView* external, bool dual, PresentTiming* timing = nullptr,
                 bool preferLatest = false);
    static CGRect fit(CGRect frame, double width, double height);
    void setPictureAspect(float aspect) { pictureAspect = aspect; }
    float topPictureAspect() const { return pictureAspect; }
    CGRect picture(CGRect frame) const {
        const bool topScreen = textureSize.width > textureSize.height * 1.5;
        return topScreen ? fit(frame, pictureAspect, 1)
                         : fit(frame, textureSize.width, textureSize.height);
    }
    void softwareFrame(const void* data, unsigned width, unsigned height, size_t pitch);
    bool ready() const { return interface.device != VK_NULL_HANDLE; }

    retro_hw_render_interface_vulkan interface{};
private:
    float pictureAspect = 400.f / 240.f;
    CGSize textureSize = CGSizeMake(400, 240);
    static constexpr uint32_t kSlotCount = 2;
    struct FrameSlot {
        VkImage image = VK_NULL_HANDLE;
        VkFence vkDone = VK_NULL_HANDLE;
        bool vkPending = false;
        id<MTLCommandBuffer> metalDone = nil;
    };
    FrameSlot slots[kSlotCount]{};
    std::mutex queueMutex;
    uint32_t writeSlot = 0;
    int latestSlot = -1;
    int previousSlot = -1;
    uint64_t submitCount = 0;
    uint64_t lastPresentedSubmitCount = 0;
    id<MTLTexture> softwareTexture;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipeline;
};
