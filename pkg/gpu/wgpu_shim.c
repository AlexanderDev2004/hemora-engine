// Synchronous trampolines and small descriptor builders over wgpu-native's C API.
// Blood cannot pass C function pointers to async callbacks or take addresses of
// nested descriptor arrays, so those three jobs live here. Everything else
// (instance, device, buffers, textures, pipelines, passes, submit, present,
// readback) is driven from Blood via `extern service` declarations.
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char spike_error[512];

static void set_error_msg(WGPUStringView message) {
    if (message.data == NULL || message.length == 0) {
        spike_error[0] = 0;
        return;
    }
    size_t n = message.length < sizeof(spike_error) - 1 ? message.length : sizeof(spike_error) - 1;
    memcpy(spike_error, message.data, n);
    spike_error[n] = 0;
}

const char* spike_wgpu_last_error(void) {
    return spike_error;
}

WGPUInstance spike_wgpu_create_instance(void) {
    return wgpuCreateInstance(NULL);
}

typedef struct {
    WGPUAdapter adapter;
    WGPUDevice device;
    int ok;
} SpikeRequest;

static void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                       WGPUStringView message, void* userdata1, void* userdata2) {
    (void)userdata2;
    SpikeRequest* r = (SpikeRequest*)userdata1;
    if (status == WGPURequestAdapterStatus_Success && adapter != NULL) {
        r->adapter = adapter;
        r->ok = 1;
    } else {
        set_error_msg(message);
    }
}

WGPUAdapter spike_wgpu_request_adapter(WGPUInstance instance, WGPUSurface surface) {
    SpikeRequest r = {0};
    WGPURequestAdapterOptions options = {0};
    options.featureLevel = WGPUFeatureLevel_Core;
    options.powerPreference = WGPUPowerPreference_Undefined;
    options.backendType = WGPUBackendType_Undefined;
    options.compatibleSurface = surface;

    WGPURequestAdapterCallbackInfo cb = {0};
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = on_adapter;
    cb.userdata1 = &r;

    // wgpu-native v29 invokes the adapter callback synchronously before returning.
    wgpuInstanceRequestAdapter(instance, &options, cb);
    if (!r.ok) {
        if (spike_error[0] == 0) snprintf(spike_error, sizeof spike_error, "adapter request failed");
        return NULL;
    }
    return r.adapter;
}

static void on_device(WGPURequestDeviceStatus status, WGPUDevice device,
                      WGPUStringView message, void* userdata1, void* userdata2) {
    (void)userdata2;
    SpikeRequest* r = (SpikeRequest*)userdata1;
    if (status == WGPURequestDeviceStatus_Success && device != NULL) {
        r->device = device;
        r->ok = 1;
    } else {
        set_error_msg(message);
    }
}

WGPUDevice spike_wgpu_request_device(WGPUInstance instance, WGPUAdapter adapter) {
    SpikeRequest r = {0};
    WGPUDeviceDescriptor desc = {0};

    WGPURequestDeviceCallbackInfo cb = {0};
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = on_device;
    cb.userdata1 = &r;

    // wgpu-native v29 invokes the device callback synchronously before returning.
    (void)instance;
    wgpuAdapterRequestDevice(adapter, &desc, cb);
    if (!r.ok) {
        if (spike_error[0] == 0) snprintf(spike_error, sizeof spike_error, "device request failed");
        return NULL;
    }
    return r.device;
}

typedef struct {
    int done;
    int ok;
} SpikeMap;

static void on_map(WGPUMapAsyncStatus status, WGPUStringView message,
                   void* userdata1, void* userdata2) {
    (void)userdata2;
    SpikeMap* m = (SpikeMap*)userdata1;
    m->done = 1;
    if (status == WGPUMapAsyncStatus_Success) {
        m->ok = 1;
    } else {
        set_error_msg(message);
    }
}

int spike_wgpu_map_read(WGPUDevice device, WGPUBuffer buffer, uint64_t offset,
                        uint64_t size, uint8_t* dst, size_t dst_len) {
    if (dst == NULL || dst_len < size) return 0;
    SpikeMap m = {0};
    WGPUBufferMapCallbackInfo cb = {0};
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = on_map;
    cb.userdata1 = &m;

    wgpuBufferMapAsync(buffer, WGPUMapMode_Read, (size_t)offset, (size_t)size, cb);
    for (int i = 0; i < 1000 && !m.done; i++) {
        wgpuDevicePoll(device, 1, NULL);
    }
    if (!m.done || !m.ok) return 0;
    const void* p = wgpuBufferGetMappedRange(buffer, (size_t)offset, (size_t)size);
    if (p == NULL) return 0;
    memcpy(dst, p, (size_t)size);
    wgpuBufferUnmap(buffer);
    return 1;
}

WGPUSurface spike_wgpu_create_surface_xlib(WGPUInstance instance, void* display, uint64_t window) {
    WGPUSurfaceSourceXlibWindow source = {0};
    source.chain.next = NULL;
    source.chain.sType = WGPUSType_SurfaceSourceXlibWindow;
    source.display = display;
    source.window = window;

    WGPUSurfaceDescriptor desc = {0};
    desc.nextInChain = (WGPUChainedStruct*)&source;
    desc.label = (WGPUStringView){"hemora", 6};
    return wgpuInstanceCreateSurface(instance, &desc);
}

WGPUTexture spike_wgpu_next_texture(WGPUSurface surface, uint32_t* out_status) {
    WGPUSurfaceTexture st = {0};
    wgpuSurfaceGetCurrentTexture(surface, &st);
    if (out_status) *out_status = (uint32_t)st.status;
    if (st.status == WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal ||
        st.status == WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        return st.texture;
    }
    return NULL;
}

uint32_t spike_wgpu_pick_format(WGPUSurface surface, WGPUAdapter adapter) {
    WGPUSurfaceCapabilities caps = {0};
    if (wgpuSurfaceGetCapabilities(surface, adapter, &caps) != WGPUStatus_Success) {
        snprintf(spike_error, sizeof spike_error, "surface capabilities failed");
        return 0;
    }
    uint32_t chosen = 0;
    for (size_t i = 0; i < caps.formatCount; i++) {
        if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm) { chosen = WGPUTextureFormat_BGRA8Unorm; break; }
        if (chosen == 0) chosen = (uint32_t)caps.formats[i];
    }
    return chosen;
}

WGPUShaderModule spike_wgpu_create_shader_module(WGPUDevice device, const char* code, size_t len) {
    WGPUShaderSourceWGSL source = {0};
    source.chain.next = NULL;
    source.chain.sType = WGPUSType_ShaderSourceWGSL;
    source.code = (WGPUStringView){code, len};

    WGPUShaderModuleDescriptor desc = {0};
    desc.nextInChain = (WGPUChainedStruct*)&source;
    desc.label = (WGPUStringView){"hemora_sprites", 14};
    return wgpuDeviceCreateShaderModule(device, &desc);
}

typedef struct {
    uint32_t format;
    uint64_t offset;
    uint32_t shader_location;
} SpikeVertexAttr;

WGPUBindGroupLayout spike_wgpu_create_sprite_bind_group_layout(WGPUDevice device) {
    WGPUBindGroupLayoutEntry entries[2];
    memset(entries, 0, sizeof entries);
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Fragment;
    entries[0].texture.sampleType = WGPUTextureSampleType_Float;
    entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].sampler.type = WGPUSamplerBindingType_Filtering;

    WGPUBindGroupLayoutDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_sprite", 12};
    desc.entryCount = 2;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroupLayout(device, &desc);
}

WGPUBindGroup spike_wgpu_create_bind_group(WGPUDevice device, WGPUBindGroupLayout layout,
                                           WGPUTextureView view, WGPUSampler sampler) {
    WGPUBindGroupEntry entries[2];
    memset(entries, 0, sizeof entries);
    entries[0].binding = 0;
    entries[0].textureView = view;
    entries[1].binding = 1;
    entries[1].sampler = sampler;

    WGPUBindGroupDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_sprite", 12};
    desc.layout = layout;
    desc.entryCount = 2;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(device, &desc);
}

WGPURenderPipeline spike_wgpu_create_pipeline(WGPUDevice device, WGPUShaderModule module,
                                              uint32_t format, const SpikeVertexAttr* attrs,
                                              size_t attr_count, uint64_t stride,
                                              WGPUBindGroupLayout bind_group_layout) {
    if (attr_count > 16) return NULL;
    WGPUVertexAttribute va[16];
    memset(va, 0, sizeof va);
    for (size_t i = 0; i < attr_count; i++) {
        va[i].nextInChain = NULL;
        va[i].format = (WGPUVertexFormat)attrs[i].format;
        va[i].offset = attrs[i].offset;
        va[i].shaderLocation = attrs[i].shader_location;
    }

    WGPUVertexBufferLayout layout = {0};
    layout.stepMode = WGPUVertexStepMode_Vertex;
    layout.arrayStride = stride;
    layout.attributeCount = attr_count;
    layout.attributes = va;

    WGPUVertexState vertex = {0};
    vertex.module = module;
    vertex.entryPoint = (WGPUStringView){"vs_main", 7};
    vertex.bufferCount = 1;
    vertex.buffers = &layout;

    WGPUPrimitiveState primitive = {0};
    primitive.topology = WGPUPrimitiveTopology_TriangleList;
    primitive.frontFace = WGPUFrontFace_CCW;
    primitive.cullMode = WGPUCullMode_None;

    WGPUMultisampleState multisample = {0};
    multisample.count = 1;
    multisample.mask = 0xFFFFFFFFu;

    WGPUBlendState blend = {0};
    blend.color.operation = WGPUBlendOperation_Add;
    blend.color.srcFactor = WGPUBlendFactor_SrcAlpha;
    blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    blend.alpha.operation = WGPUBlendOperation_Add;
    blend.alpha.srcFactor = WGPUBlendFactor_One;
    blend.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;

    WGPUColorTargetState target = {0};
    target.format = (WGPUTextureFormat)format;
    target.blend = &blend;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = {0};
    fragment.module = module;
    fragment.entryPoint = (WGPUStringView){"fs_main", 7};
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPUPipelineLayoutDescriptor pl = {0};
    pl.label = (WGPUStringView){"hemora_sprites", 14};
    pl.bindGroupLayoutCount = 1;
    pl.bindGroupLayouts = &bind_group_layout;
    WGPUPipelineLayout pipeline_layout = wgpuDeviceCreatePipelineLayout(device, &pl);

    WGPURenderPipelineDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_sprites", 14};
    desc.layout = pipeline_layout;
    desc.vertex = vertex;
    desc.primitive = primitive;
    desc.multisample = multisample;
    desc.fragment = &fragment;

    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &desc);
    wgpuPipelineLayoutRelease(pipeline_layout);
    return pipeline;
}

WGPURenderPassEncoder spike_wgpu_begin_pass(WGPUCommandEncoder encoder, WGPUTextureView view,
                                            double r, double g, double b, double a,
                                            uint32_t load_op) {
    WGPURenderPassColorAttachment att = {0};
    att.view = view;
    att.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
    att.resolveTarget = NULL;
    att.loadOp = (WGPULoadOp)load_op;
    att.storeOp = WGPUStoreOp_Store;
    att.clearValue = (WGPUColor){r, g, b, a};

    WGPURenderPassDescriptor desc = {0};
    desc.colorAttachmentCount = 1;
    desc.colorAttachments = &att;
    return wgpuCommandEncoderBeginRenderPass(encoder, &desc);
}

WGPUBindGroupLayout spike_wgpu_create_mesh_bind_group_layout(WGPUDevice device) {
    WGPUBindGroupLayoutEntry entry = {0};
    entry.binding = 0;
    entry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    entry.buffer.type = WGPUBufferBindingType_Uniform;
    entry.buffer.minBindingSize = 208;

    WGPUBindGroupLayoutDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_mesh", 10};
    desc.entryCount = 1;
    desc.entries = &entry;
    return wgpuDeviceCreateBindGroupLayout(device, &desc);
}

// Group 1 of the mesh pipeline: base color texture, normal map, and sampler.
WGPUBindGroupLayout spike_wgpu_create_material_bind_group_layout(WGPUDevice device) {
    WGPUBindGroupLayoutEntry entries[3];
    memset(entries, 0, sizeof entries);
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Fragment;
    entries[0].texture.sampleType = WGPUTextureSampleType_Float;
    entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].texture.sampleType = WGPUTextureSampleType_Float;
    entries[1].texture.viewDimension = WGPUTextureViewDimension_2D;
    entries[2].binding = 2;
    entries[2].visibility = WGPUShaderStage_Fragment;
    entries[2].sampler.type = WGPUSamplerBindingType_Filtering;

    WGPUBindGroupLayoutDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_material", 14};
    desc.entryCount = 3;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroupLayout(device, &desc);
}

WGPUBindGroup spike_wgpu_create_material_bind_group(WGPUDevice device, WGPUBindGroupLayout layout,
                                                    WGPUTextureView base_view, WGPUTextureView normal_view,
                                                    WGPUSampler sampler) {
    WGPUBindGroupEntry entries[3];
    memset(entries, 0, sizeof entries);
    entries[0].binding = 0;
    entries[0].textureView = base_view;
    entries[1].binding = 1;
    entries[1].textureView = normal_view;
    entries[2].binding = 2;
    entries[2].sampler = sampler;

    WGPUBindGroupDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_material", 14};
    desc.layout = layout;
    desc.entryCount = 3;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(device, &desc);
}

WGPUBindGroup spike_wgpu_create_mesh_bind_group(WGPUDevice device, WGPUBindGroupLayout layout,
                                                WGPUBuffer buffer, uint64_t offset, uint64_t size) {
    WGPUBindGroupEntry entry = {0};
    entry.binding = 0;
    entry.buffer = buffer;
    entry.offset = offset;
    entry.size = size;

    WGPUBindGroupDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_mesh", 10};
    desc.layout = layout;
    desc.entryCount = 1;
    desc.entries = &entry;
    return wgpuDeviceCreateBindGroup(device, &desc);
}

WGPURenderPipeline spike_wgpu_create_mesh_pipeline(WGPUDevice device, WGPUShaderModule module,
                                                   uint32_t color_format, uint32_t depth_format,
                                                   WGPUBindGroupLayout scene_layout,
                                                   WGPUBindGroupLayout material_layout) {
    WGPUVertexAttribute attrs[3];
    memset(attrs, 0, sizeof attrs);
    attrs[0].format = WGPUVertexFormat_Float32x3;
    attrs[0].offset = 0;
    attrs[0].shaderLocation = 0;
    attrs[1].format = WGPUVertexFormat_Float32x3;
    attrs[1].offset = 12;
    attrs[1].shaderLocation = 1;
    attrs[2].format = WGPUVertexFormat_Float32x2;
    attrs[2].offset = 24;
    attrs[2].shaderLocation = 2;

    WGPUVertexBufferLayout layout = {0};
    layout.stepMode = WGPUVertexStepMode_Vertex;
    layout.arrayStride = 32;
    layout.attributeCount = 3;
    layout.attributes = attrs;

    WGPUVertexState vertex = {0};
    vertex.module = module;
    vertex.entryPoint = (WGPUStringView){"vs_main", 7};
    vertex.bufferCount = 1;
    vertex.buffers = &layout;

    WGPUPrimitiveState primitive = {0};
    primitive.topology = WGPUPrimitiveTopology_TriangleList;
    primitive.frontFace = WGPUFrontFace_CCW;
    primitive.cullMode = WGPUCullMode_None;

    WGPUMultisampleState multisample = {0};
    multisample.count = 1;
    multisample.mask = 0xFFFFFFFFu;

    WGPUColorTargetState target = {0};
    target.format = (WGPUTextureFormat)color_format;
    target.blend = NULL;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = {0};
    fragment.module = module;
    fragment.entryPoint = (WGPUStringView){"fs_main", 7};
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPUDepthStencilState depth = {0};
    depth.format = (WGPUTextureFormat)depth_format;
    depth.depthWriteEnabled = WGPUOptionalBool_True;
    depth.depthCompare = WGPUCompareFunction_LessEqual;
    depth.stencilFront.compare = WGPUCompareFunction_Always;
    depth.stencilFront.failOp = WGPUStencilOperation_Keep;
    depth.stencilFront.depthFailOp = WGPUStencilOperation_Keep;
    depth.stencilFront.passOp = WGPUStencilOperation_Keep;
    depth.stencilBack = depth.stencilFront;
    depth.stencilReadMask = 0xFFFFFFFFu;
    depth.stencilWriteMask = 0xFFFFFFFFu;

    WGPUBindGroupLayout layouts[2] = {scene_layout, material_layout};
    WGPUPipelineLayoutDescriptor pl = {0};
    pl.label = (WGPUStringView){"hemora_mesh", 10};
    pl.bindGroupLayoutCount = 2;
    pl.bindGroupLayouts = layouts;
    WGPUPipelineLayout pipeline_layout = wgpuDeviceCreatePipelineLayout(device, &pl);

    WGPURenderPipelineDescriptor desc = {0};
    desc.label = (WGPUStringView){"hemora_mesh", 10};
    desc.layout = pipeline_layout;
    desc.vertex = vertex;
    desc.primitive = primitive;
    desc.depthStencil = &depth;
    desc.multisample = multisample;
    desc.fragment = &fragment;

    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device, &desc);
    wgpuPipelineLayoutRelease(pipeline_layout);
    return pipeline;
}

WGPURenderPassEncoder spike_wgpu_begin_pass_depth(WGPUCommandEncoder encoder, WGPUTextureView color_view,
                                                  WGPUTextureView depth_view, double r, double g,
                                                  double b, double a, uint32_t load_op) {
    WGPURenderPassColorAttachment att = {0};
    att.view = color_view;
    att.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
    att.resolveTarget = NULL;
    att.loadOp = (WGPULoadOp)load_op;
    att.storeOp = WGPUStoreOp_Store;
    att.clearValue = (WGPUColor){r, g, b, a};

    WGPURenderPassDepthStencilAttachment depth = {0};
    depth.view = depth_view;
    depth.depthLoadOp = WGPULoadOp_Clear;
    depth.depthStoreOp = WGPUStoreOp_Store;
    depth.depthClearValue = 1.0f;
    depth.depthReadOnly = 0;
    depth.stencilLoadOp = WGPULoadOp_Clear;
    depth.stencilStoreOp = WGPUStoreOp_Discard;
    depth.stencilClearValue = 0;
    depth.stencilReadOnly = 0;

    WGPURenderPassDescriptor desc = {0};
    desc.colorAttachmentCount = 1;
    desc.colorAttachments = &att;
    desc.depthStencilAttachment = &depth;
    return wgpuCommandEncoderBeginRenderPass(encoder, &desc);
}
