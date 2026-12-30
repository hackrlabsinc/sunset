// A small part of WebGPU, for compute shaders that read and write buffers and textures.
//
// wgpu-native returns an object even when it couldn't make it, and using that ends the program. So
// everything here happens inside of error scopes. After the first error the device counts as lost:
// every call does nothing from then on, and the app goes on without it. Only a new buffer or texture
// that finds no memory is harmless, which wgpu goes on after as well.
#include <stdint.h>
#include <string.h>

#if defined(__linux__) && defined(__has_include)
#if __has_include(<webgpu/wgpu.h>)
#define HAS_WGPU 1
#endif
#endif

typedef struct sunset_graphics_binding {
    uint64_t handle; // of a buffer or a texture
    uint64_t offset;
    uint64_t size; // 0 for the whole buffer
    uint32_t kind; // 0 a storage buffer, 1 a uniform buffer, 2 a texture to write to, 3 nothing
    uint32_t unused;
} sunset_graphics_binding;

#ifdef HAS_WGPU
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

// Links the library, but only where its headers are.
static const char library[] __attribute__((used, section(".blood.deplibs"), aligned(1))) = "wgpu_native";

#define MAX_BINDINGS 8u

typedef struct Gpu {
    WGPUDevice device;
    WGPUQueue queue;
    WGPUCommandEncoder encoder;
    WGPUComputePassEncoder pass;
    WGPUComputePipeline pipeline; // the one that is set in `pass`
    bool is_lost;
    bool is_full; // the next buffer or texture finds no memory, for tests
    // Only for a device of its own.
    WGPUInstance instance;
    WGPUAdapter adapter;
} Gpu;

typedef struct Texture {
    WGPUTexture texture;
    WGPUTextureView written; // plain numbers
    WGPUTextureView shown;   // the same bytes as sRGB
    uint32_t width, height;
} Texture;

// wgpu-native 29 calls it a validation error when a new buffer or texture finds no memory. Only the
// text tells.
static bool is_out_of_memory(WGPUErrorType type, WGPUStringView message) {
    static const char text[] = "Not enough memory left";
    if (type == WGPUErrorType_OutOfMemory) return true;
    if (!message.data || message.length == WGPU_STRLEN) return false;
    for (size_t i = 0; i + sizeof text - 1 <= message.length; i++) {
        if (memcmp(message.data + i, text, sizeof text - 1) == 0) return true;
    }
    return false;
}

// `is_full` is only there where having no memory is harmless.
static void on_error(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *gpu, void *is_full) {
    if (status == WGPUPopErrorScopeStatus_Success && type == WGPUErrorType_NoError) return;
    if (status == WGPUPopErrorScopeStatus_Success && is_full && is_out_of_memory(type, message)) {
        *(bool *)is_full = true;
        return;
    }
    ((Gpu *)gpu)->is_lost = true;
    fprintf(stderr, "sunset: the graphics card isn't used any more: %.*s\n", (int)message.length, message.data ? message.data : "");
}

static void push_scopes(Gpu *gpu) {
    wgpuDevicePushErrorScope(gpu->device, WGPUErrorFilter_Validation);
    wgpuDevicePushErrorScope(gpu->device, WGPUErrorFilter_OutOfMemory);
}

// wgpu-native answers before it returns.
static void pop_scopes_of_memory(Gpu *gpu, bool *is_full) {
    WGPUPopErrorScopeCallbackInfo pop = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    pop.mode = WGPUCallbackMode_AllowSpontaneous;
    pop.callback = on_error;
    pop.userdata1 = gpu;
    pop.userdata2 = is_full;
    wgpuDevicePopErrorScope(gpu->device, pop);
    wgpuDevicePopErrorScope(gpu->device, pop);
}

static void pop_scopes(Gpu *gpu) { pop_scopes_of_memory(gpu, NULL); }

static bool take_full(Gpu *gpu) {
    bool is_full = gpu->is_full;
    gpu->is_full = false;
    return is_full;
}

// Only for a device of its own.
void sunset_graphics_lose(uint64_t handle) { wgpuDeviceDestroy(((Gpu *)(uintptr_t)handle)->device); }

void sunset_graphics_fill(uint64_t handle) { ((Gpu *)(uintptr_t)handle)->is_full = true; }

uint64_t sunset_graphics_open(uint64_t device) {
    Gpu *gpu = device ? calloc(1, sizeof *gpu) : NULL;
    if (!gpu) return 0;
    gpu->device = (WGPUDevice)(uintptr_t)device;
    gpu->queue = wgpuDeviceGetQueue(gpu->device);
    return (uint64_t)(uintptr_t)gpu;
}

static void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void *out, void *unused) {
    (void)message; (void)unused;
    if (status == WGPURequestAdapterStatus_Success) *(WGPUAdapter *)out = adapter;
}

static void on_device(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void *out, void *unused) {
    (void)message; (void)unused;
    if (status == WGPURequestDeviceStatus_Success) *(WGPUDevice *)out = device;
}

void sunset_graphics_close(uint64_t handle) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (!gpu) return;
    if (gpu->pass) wgpuComputePassEncoderRelease(gpu->pass);
    if (gpu->encoder) wgpuCommandEncoderRelease(gpu->encoder);
    if (gpu->queue) wgpuQueueRelease(gpu->queue);
    if (gpu->instance) {
        if (gpu->device) wgpuDeviceRelease(gpu->device);
        if (gpu->adapter) wgpuAdapterRelease(gpu->adapter);
        wgpuInstanceRelease(gpu->instance);
    }
    free(gpu);
}

// A device without a window. `SUNSET_GPU` chooses between "low", "high" and "software".
uint64_t sunset_graphics_open_own(void) {
    Gpu *gpu = calloc(1, sizeof *gpu);
    if (!gpu) return 0;
    const char *wanted = getenv("SUNSET_GPU");
    gpu->instance = wgpuCreateInstance(NULL);
    if (!gpu->instance) { free(gpu); return 0; }
    WGPUInstanceEnumerateAdapterOptions vulkan = {.backends = WGPUInstanceBackend_Vulkan};
    WGPUAdapter found[16] = {0};
    size_t count = wgpuInstanceEnumerateAdapters(gpu->instance, &vulkan, NULL);
    if (wanted && strcmp(wanted, "software") == 0 && count <= 16) {
        count = wgpuInstanceEnumerateAdapters(gpu->instance, &vulkan, found);
        for (size_t i = 0; i < count; i++) {
            WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
            bool is_software = wgpuAdapterGetInfo(found[i], &info) == WGPUStatus_Success && info.adapterType == WGPUAdapterType_CPU;
            wgpuAdapterInfoFreeMembers(info);
            if (is_software && !gpu->adapter) gpu->adapter = found[i]; else wgpuAdapterRelease(found[i]);
        }
    } else if (count > 0) {
        WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
        options.backendType = WGPUBackendType_Vulkan;
        options.powerPreference = wanted && strcmp(wanted, "low") == 0 ? WGPUPowerPreference_LowPower : WGPUPowerPreference_HighPerformance;
        WGPURequestAdapterCallbackInfo callback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
        callback.mode = WGPUCallbackMode_AllowSpontaneous;
        callback.callback = on_adapter;
        callback.userdata1 = &gpu->adapter;
        wgpuInstanceRequestAdapter(gpu->instance, &options, callback);
    }
    WGPULimits most = WGPU_LIMITS_INIT;
    if (gpu->adapter && wgpuAdapterGetLimits(gpu->adapter, &most) == WGPUStatus_Success) {
        WGPULimits limits = WGPU_LIMITS_INIT;
        limits.maxBufferSize = most.maxBufferSize;
        limits.maxStorageBufferBindingSize = most.maxStorageBufferBindingSize;
        WGPUDeviceDescriptor desc = WGPU_DEVICE_DESCRIPTOR_INIT;
        desc.requiredLimits = &limits;
        WGPURequestDeviceCallbackInfo callback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        callback.mode = WGPUCallbackMode_AllowSpontaneous;
        callback.callback = on_device;
        callback.userdata1 = &gpu->device;
        wgpuAdapterRequestDevice(gpu->adapter, &desc, callback);
    }
    if (!gpu->device) { sunset_graphics_close((uint64_t)(uintptr_t)gpu); return 0; }
    gpu->queue = wgpuDeviceGetQueue(gpu->device);
    return (uint64_t)(uintptr_t)gpu;
}

uint32_t sunset_graphics_is_lost(uint64_t handle) { return ((Gpu *)(uintptr_t)handle)->is_lost; }

// The most bytes that a shader can read from one buffer.
uint64_t sunset_graphics_largest_buffer(uint64_t handle) {
    WGPULimits limits = WGPU_LIMITS_INIT;
    wgpuDeviceGetLimits(((Gpu *)(uintptr_t)handle)->device, &limits);
    return limits.maxBufferSize < limits.maxStorageBufferBindingSize ? limits.maxBufferSize : limits.maxStorageBufferBindingSize;
}

uint64_t sunset_graphics_buffer(uint64_t handle, uint64_t size, uint32_t is_uniform) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (gpu->is_lost || take_full(gpu)) return 0;
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc | (is_uniform ? WGPUBufferUsage_Uniform : WGPUBufferUsage_Storage);
    desc.size = size;
    push_scopes(gpu);
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(gpu->device, &desc);
    bool is_full = false;
    pop_scopes_of_memory(gpu, &is_full);
    if (!gpu->is_lost && !is_full) return (uint64_t)(uintptr_t)buffer;
    if (buffer) wgpuBufferRelease(buffer);
    return 0;
}

// Submitted work keeps what it uses.
void sunset_graphics_free_buffer(uint64_t buffer) { if (buffer) wgpuBufferRelease((WGPUBuffer)(uintptr_t)buffer); }

// Goes before all work that wasn't submitted yet. The offset and size are multiples of 4.
static void write(Gpu *gpu, uint64_t buffer, uint64_t offset, const void *data, size_t size) {
    if (gpu->is_lost || !buffer || size == 0) return;
    push_scopes(gpu);
    wgpuQueueWriteBuffer(gpu->queue, (WGPUBuffer)(uintptr_t)buffer, offset, data, size);
    pop_scopes(gpu);
}
void sunset_graphics_write16(uint64_t gpu, uint64_t buffer, uint64_t offset, const uint16_t *data, size_t count) { write((Gpu *)(uintptr_t)gpu, buffer, offset, data, count * 2); }
void sunset_graphics_write32(uint64_t gpu, uint64_t buffer, uint64_t offset, const uint32_t *data, size_t count) { write((Gpu *)(uintptr_t)gpu, buffer, offset, data, count * 4); }

uint64_t sunset_graphics_texture(uint64_t handle, uint32_t width, uint32_t height) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    Texture *out = gpu->is_lost || take_full(gpu) ? NULL : calloc(1, sizeof *out);
    if (!out) return 0;
    WGPUTextureFormat shown = WGPUTextureFormat_RGBA8UnormSrgb;
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.usage = WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc;
    desc.size = (WGPUExtent3D){width, height, 1};
    desc.format = WGPUTextureFormat_RGBA8Unorm;
    desc.viewFormatCount = 1;
    desc.viewFormats = &shown;
    out->width = width;
    out->height = height;
    bool is_full = false;
    push_scopes(gpu);
    out->texture = wgpuDeviceCreateTexture(gpu->device, &desc);
    pop_scopes_of_memory(gpu, &is_full);
    // A view of a texture that has no memory would be another error.
    push_scopes(gpu);
    if (out->texture && !is_full && !gpu->is_lost) {
        WGPUTextureViewDescriptor view = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        view.format = WGPUTextureFormat_RGBA8Unorm;
        view.dimension = WGPUTextureViewDimension_2D;
        view.mipLevelCount = view.arrayLayerCount = 1;
        view.usage = WGPUTextureUsage_StorageBinding;
        out->written = wgpuTextureCreateView(out->texture, &view);
        view.format = shown;
        view.usage = WGPUTextureUsage_TextureBinding;
        out->shown = wgpuTextureCreateView(out->texture, &view);
    }
    pop_scopes(gpu);
    if (!gpu->is_lost && out->written && out->shown) return (uint64_t)(uintptr_t)out;
    void sunset_graphics_free_texture(uint64_t);
    sunset_graphics_free_texture((uint64_t)(uintptr_t)out);
    return 0;
}

void sunset_graphics_free_texture(uint64_t handle) {
    Texture *texture = (Texture *)(uintptr_t)handle;
    if (!texture) return;
    if (texture->shown) wgpuTextureViewRelease(texture->shown);
    if (texture->written) wgpuTextureViewRelease(texture->written);
    if (texture->texture) wgpuTextureRelease(texture->texture);
    free(texture);
}

uint64_t sunset_graphics_view(uint64_t texture) { return texture ? (uint64_t)(uintptr_t)((Texture *)(uintptr_t)texture)->shown : 0; }

uint64_t sunset_graphics_pipeline(uint64_t handle, const char *code, size_t length) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (gpu->is_lost) return 0;
    WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
    source.code = (WGPUStringView){.data = code, .length = length};
    WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    desc.nextInChain = &source.chain;
    push_scopes(gpu);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(gpu->device, &desc);
    pop_scopes(gpu);
    WGPUComputePipeline pipeline = NULL;
    if (module && !gpu->is_lost) {
        WGPUComputePipelineDescriptor compute = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        compute.compute.module = module;
        compute.compute.entryPoint = (WGPUStringView){.data = "main", .length = 4};
        push_scopes(gpu);
        pipeline = wgpuDeviceCreateComputePipeline(gpu->device, &compute);
        pop_scopes(gpu);
    }
    if (module) wgpuShaderModuleRelease(module);
    if (!gpu->is_lost) return (uint64_t)(uintptr_t)pipeline;
    if (pipeline) wgpuComputePipelineRelease(pipeline);
    return 0;
}

void sunset_graphics_free_pipeline(uint64_t pipeline) { if (pipeline) wgpuComputePipelineRelease((WGPUComputePipeline)(uintptr_t)pipeline); }

// Between `begin` and `submit`, errors collect in one pair of scopes.
static bool begin(Gpu *gpu) {
    if (gpu->is_lost) return false;
    if (gpu->encoder) return true;
    push_scopes(gpu);
    gpu->encoder = wgpuDeviceCreateCommandEncoder(gpu->device, NULL);
    pop_scopes(gpu);
    return gpu->encoder && !gpu->is_lost;
}

static void end_pass(Gpu *gpu) {
    if (!gpu->pass) return;
    wgpuComputePassEncoderEnd(gpu->pass);
    wgpuComputePassEncoderRelease(gpu->pass);
    gpu->pass = NULL;
    gpu->pipeline = NULL;
}

void sunset_graphics_copy(uint64_t handle, uint64_t from, uint64_t to, uint64_t size) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (!from || !to || !begin(gpu)) return;
    push_scopes(gpu);
    end_pass(gpu);
    wgpuCommandEncoderCopyBufferToBuffer(gpu->encoder, (WGPUBuffer)(uintptr_t)from, 0, (WGPUBuffer)(uintptr_t)to, 0, size);
    pop_scopes(gpu);
}

void sunset_graphics_dispatch(uint64_t handle, uint64_t pipeline, const sunset_graphics_binding *bindings, size_t count, uint32_t x, uint32_t y) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (!pipeline || count > MAX_BINDINGS || !begin(gpu)) return;
    WGPUComputePipeline wanted = (WGPUComputePipeline)(uintptr_t)pipeline;
    WGPUBindGroupEntry entries[MAX_BINDINGS];
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        if (bindings[i].kind == 3) continue;
        WGPUBindGroupEntry *entry = &entries[used++];
        *entry = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT;
        entry->binding = (uint32_t)i;
        if (!bindings[i].handle) { gpu->is_lost = true; return; }
        if (bindings[i].kind == 2) { entry->textureView = ((Texture *)(uintptr_t)bindings[i].handle)->written; continue; }
        entry->buffer = (WGPUBuffer)(uintptr_t)bindings[i].handle;
        entry->offset = bindings[i].offset;
        entry->size = bindings[i].size ? bindings[i].size : WGPU_WHOLE_SIZE;
    }
    push_scopes(gpu);
    WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(wanted, 0);
    WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    desc.layout = layout;
    desc.entryCount = used;
    desc.entries = entries;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(gpu->device, &desc);
    pop_scopes(gpu);
    if (!gpu->is_lost) {
        push_scopes(gpu);
        if (!gpu->pass) gpu->pass = wgpuCommandEncoderBeginComputePass(gpu->encoder, NULL);
        if (gpu->pipeline != wanted) wgpuComputePassEncoderSetPipeline(gpu->pass, wanted);
        gpu->pipeline = wanted;
        wgpuComputePassEncoderSetBindGroup(gpu->pass, 0, group, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(gpu->pass, x, y, 1);
        pop_scopes(gpu);
    }
    if (group) wgpuBindGroupRelease(group);
    if (layout) wgpuBindGroupLayoutRelease(layout);
}

// Returns 1 if the work is on its way.
uint32_t sunset_graphics_submit(uint64_t handle) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (!gpu->encoder) return !gpu->is_lost;
    push_scopes(gpu);
    end_pass(gpu);
    WGPUCommandBuffer commands = gpu->is_lost ? NULL : wgpuCommandEncoderFinish(gpu->encoder, NULL);
    pop_scopes(gpu);
    wgpuCommandEncoderRelease(gpu->encoder);
    gpu->encoder = NULL;
    // An error here would end the program, whatever the scopes are. `Finish` finds a lost device, and
    // nothing destroys a buffer or texture before its last user is gone.
    if (commands && !gpu->is_lost) wgpuQueueSubmit(gpu->queue, 1, &commands);
    if (commands) wgpuCommandBufferRelease(commands);
    return !gpu->is_lost;
}

// Waits until all submitted work is done.
void sunset_graphics_wait(uint64_t handle) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    if (!gpu->is_lost) wgpuDevicePoll(gpu->device, true, NULL);
}

static void on_map(WGPUMapAsyncStatus status, WGPUStringView message, void *out, void *unused) {
    (void)message; (void)unused;
    *(bool *)out = status == WGPUMapAsyncStatus_Success;
}

// Waits, and copies the rows of a texture. Returns 1 if it could.
uint32_t sunset_graphics_read(uint64_t handle, uint64_t from, uint8_t *out, size_t size) {
    Gpu *gpu = (Gpu *)(uintptr_t)handle;
    Texture *texture = (Texture *)(uintptr_t)from;
    if (!texture || size != (size_t)texture->width * texture->height * 4 || !sunset_graphics_submit(handle)) return 0;
    uint32_t row = texture->width * 4, stride = (row + 255u) & ~255u;
    uint64_t total = (uint64_t)stride * texture->height;
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    desc.size = total;
    push_scopes(gpu);
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(gpu->device, &desc);
    pop_scopes(gpu);
    bool is_mapped = false;
    if (buffer && begin(gpu)) {
        WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        source.texture = texture->texture;
        WGPUTexelCopyBufferInfo target = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        target.buffer = buffer;
        target.layout.bytesPerRow = stride;
        target.layout.rowsPerImage = texture->height;
        WGPUExtent3D extent = {texture->width, texture->height, 1};
        push_scopes(gpu);
        wgpuCommandEncoderCopyTextureToBuffer(gpu->encoder, &source, &target, &extent);
        pop_scopes(gpu);
        if (sunset_graphics_submit(handle)) {
            WGPUBufferMapCallbackInfo callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
            callback.mode = WGPUCallbackMode_AllowSpontaneous;
            callback.callback = on_map;
            callback.userdata1 = &is_mapped;
            push_scopes(gpu);
            wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, total, callback);
            pop_scopes(gpu);
            if (!gpu->is_lost) wgpuDevicePoll(gpu->device, true, NULL);
        }
    }
    const uint8_t *bytes = is_mapped ? wgpuBufferGetConstMappedRange(buffer, 0, total) : NULL;
    for (uint32_t y = 0; bytes && y < texture->height; y++) memcpy(out + (size_t)y * row, bytes + (size_t)y * stride, row);
    if (is_mapped) wgpuBufferUnmap(buffer);
    if (buffer) wgpuBufferRelease(buffer);
    return bytes != NULL;
}
#else
// Nothing can be opened, so nothing else is ever called.
uint64_t sunset_graphics_open(uint64_t device) { (void)device; return 0; }
uint64_t sunset_graphics_open_own(void) { return 0; }
void sunset_graphics_close(uint64_t gpu) { (void)gpu; }
uint32_t sunset_graphics_is_lost(uint64_t gpu) { (void)gpu; return 1; }
void sunset_graphics_fill(uint64_t gpu) { (void)gpu; }
void sunset_graphics_lose(uint64_t gpu) { (void)gpu; }
uint64_t sunset_graphics_largest_buffer(uint64_t gpu) { (void)gpu; return 0; }
uint64_t sunset_graphics_buffer(uint64_t gpu, uint64_t size, uint32_t is_uniform) { (void)gpu; (void)size; (void)is_uniform; return 0; }
void sunset_graphics_free_buffer(uint64_t buffer) { (void)buffer; }
void sunset_graphics_write16(uint64_t gpu, uint64_t buffer, uint64_t offset, const uint16_t *data, size_t count) { (void)gpu; (void)buffer; (void)offset; (void)data; (void)count; }
void sunset_graphics_write32(uint64_t gpu, uint64_t buffer, uint64_t offset, const uint32_t *data, size_t count) { (void)gpu; (void)buffer; (void)offset; (void)data; (void)count; }
uint64_t sunset_graphics_texture(uint64_t gpu, uint32_t width, uint32_t height) { (void)gpu; (void)width; (void)height; return 0; }
void sunset_graphics_free_texture(uint64_t texture) { (void)texture; }
uint64_t sunset_graphics_view(uint64_t texture) { (void)texture; return 0; }
uint64_t sunset_graphics_pipeline(uint64_t gpu, const char *code, size_t length) { (void)gpu; (void)code; (void)length; return 0; }
void sunset_graphics_free_pipeline(uint64_t pipeline) { (void)pipeline; }
void sunset_graphics_copy(uint64_t gpu, uint64_t from, uint64_t to, uint64_t size) { (void)gpu; (void)from; (void)to; (void)size; }
void sunset_graphics_dispatch(uint64_t gpu, uint64_t pipeline, const sunset_graphics_binding *bindings, size_t count, uint32_t x, uint32_t y) { (void)gpu; (void)pipeline; (void)bindings; (void)count; (void)x; (void)y; }
uint32_t sunset_graphics_submit(uint64_t gpu) { (void)gpu; return 0; }
void sunset_graphics_wait(uint64_t gpu) { (void)gpu; }
uint32_t sunset_graphics_read(uint64_t gpu, uint64_t texture, uint8_t *out, size_t size) { (void)gpu; (void)texture; (void)out; (void)size; return 0; }
#endif
