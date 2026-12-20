#pragma once
#include <vulkan/vulkan.h>
#ifndef __SWITCH__
#include <windows.h>
#endif
#define VKCALL(expr) do{auto rc=(expr);if(rc!=VK_SUCCESS){logline("%s failed %d\n",#expr,int(rc));throw std::runtime_error("Vulkan operation failed");}}while(0)
struct Gpu {
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    VkBuffer buffers[3]{};
    VkDeviceMemory memory[3]{};
    VkDescriptorSet set{};
    unsigned bufferCount=2;
    void* mapped[2]{};
    VkDescriptorSetLayout layouts{};
    VkDescriptorPool pool{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    VkShaderModule shader{};
    VkCommandPool commands{};
    VkCommandBuffer cmd{};
    PFN_vkQueueSubmit submit{};
    VkFence fence{};
    PFN_vkWaitForFences wait{};
    PFN_vkResetFences reset{};
    PFN_vkGetInstanceProcAddr lookup{};
    template<class T> T get(const char* name){
        auto fn=lookup(instance,name);
        if(!fn)throw std::runtime_error(name);
        return reinterpret_cast<T>(fn);
    }
#define VK(name) get<PFN_##name>(#name)
    void init(const Bytes& data,size_t inputSize,size_t outputSize,bool staged=false){
        bufferCount=staged?3:2;
#ifdef __SWITCH__
        lookup=vkGetInstanceProcAddr;
#else
        auto lib=LoadLibraryW(L"vulkan-1.dll");check(lib,"Vulkan loader");
        lookup=(PFN_vkGetInstanceProcAddr)GetProcAddress(lib,"vkGetInstanceProcAddr");
#endif
        check(lookup,"Vulkan entry point");
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        VKCALL(VK(vkCreateInstance)(&ci,nullptr,&instance));
        uint32_t n=0;
        VKCALL(VK(vkEnumeratePhysicalDevices)(instance,&n,nullptr));
        check(n>0,"No Vulkan GPU");
        std::vector<VkPhysicalDevice> list(n);
        VKCALL(VK(vkEnumeratePhysicalDevices)(instance,&n,list.data()));
        physical=list[0];
        VkPhysicalDeviceProperties props{};
        if(staged)for(auto candidate:list){
            VK(vkGetPhysicalDeviceProperties)(candidate,&props);
            if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU){physical=candidate;break;}
        }
        VK(vkGetPhysicalDeviceProperties)(physical,&props);
        logline("GPU %s\n",props.deviceName);
        VK(vkGetPhysicalDeviceQueueFamilyProperties)(physical,&n,nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        VK(vkGetPhysicalDeviceQueueFamilyProperties)(physical,&n,families.data());
        uint32_t q=0;
        while(q<n && !(families[q].queueFlags&VK_QUEUE_COMPUTE_BIT))++q;
        check(q<n,"Compute queue");
        float priority=1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex=q;qi.queueCount=1;qi.pQueuePriorities=&priority;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
        VKCALL(VK(vkCreateDevice)(physical,&di,nullptr,&device));
        VK(vkGetDeviceQueue)(device,q,0,&queue);
        submit=VK(vkQueueSubmit);wait=VK(vkWaitForFences);reset=VK(vkResetFences);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VKCALL(VK(vkCreateFence)(device,&fi,nullptr,&fence));
        VkPhysicalDeviceMemoryProperties mp{};
        VK(vkGetPhysicalDeviceMemoryProperties)(physical,&mp);
        VkDescriptorSetLayoutBinding bindings[2]{};
        VkDescriptorBufferInfo info[2]{};
        for(uint32_t i=0;i<bufferCount;++i){
            VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            bi.size=i==1?outputSize:inputSize;bi.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            if(staged && i==0)bi.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            if(i==2)bi.usage|=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            VKCALL(VK(vkCreateBuffer)(device,&bi,nullptr,&buffers[i]));
            VkMemoryRequirements req{};
            VK(vkGetBufferMemoryRequirements)(device,buffers[i],&req);
            uint32_t index=0;
            VkMemoryPropertyFlags flags=i==2?VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT:VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            if(staged && i==1)flags|=VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            while(index<mp.memoryTypeCount && (!(req.memoryTypeBits&(1u<<index)) ||
                  (mp.memoryTypes[index].propertyFlags&flags)!=flags))++index;
            check(index<mp.memoryTypeCount,"Compatible Vulkan memory");
            logline("Buffer %u type %u flags %x\n",i,index,mp.memoryTypes[index].propertyFlags);
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize=req.size;ai.memoryTypeIndex=index;
            VKCALL(VK(vkAllocateMemory)(device,&ai,nullptr,&memory[i]));
            VKCALL(VK(vkBindBufferMemory)(device,buffers[i],memory[i],0));
            if(i==2){info[0]={buffers[2],0,bi.size};continue;}
            VKCALL(VK(vkMapMemory)(device,memory[i],0,bi.size,0,&mapped[i]));
            bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
            info[i]={buffers[i],0,bi.size};
        }
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        li.bindingCount=2;li.pBindings=bindings;
        VKCALL(VK(vkCreateDescriptorSetLayout)(device,&li,nullptr,&layouts));
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&ps;
        VKCALL(VK(vkCreateDescriptorPool)(device,&pi,nullptr,&pool));
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=pool;alloc.descriptorSetCount=1;alloc.pSetLayouts=&layouts;

        VKCALL(VK(vkAllocateDescriptorSets)(device,&alloc,&set));
        for(unsigned i=0;i<2;i++){
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=set;write.dstBinding=i;write.descriptorCount=1;
            write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;write.pBufferInfo=&info[i];
            VK(vkUpdateDescriptorSets)(device,1,&write,0,nullptr);
        }
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=1;pl.pSetLayouts=&layouts;
        VKCALL(VK(vkCreatePipelineLayout)(device,&pl,nullptr,&layout));
        VkShaderModuleCreateInfo sh{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sh.codeSize=data.size();sh.pCode=(const uint32_t*)data.data();
        VKCALL(VK(vkCreateShaderModule)(device,&sh,nullptr,&shader));
        VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pc.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pc.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pc.stage.module=shader;pc.stage.pName="main";pc.layout=layout;
        VKCALL(VK(vkCreateComputePipelines)(device,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline));
        VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.queueFamilyIndex=q;
        VKCALL(VK(vkCreateCommandPool)(device,&cp,nullptr,&commands));
        VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cb.commandPool=commands;cb.commandBufferCount=1;
        VKCALL(VK(vkAllocateCommandBuffers)(device,&cb,&cmd));
        if(!staged)record(60,34,0);
    }
    void record(unsigned x,unsigned y,size_t bytes){
        if(bytes)VKCALL(VK(vkResetCommandPool)(device,commands,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VKCALL(VK(vkBeginCommandBuffer)(cmd,&begin));
        if(bytes){
            VkBufferCopy copy{0,0,bytes};
            VK(vkCmdCopyBuffer)(cmd,buffers[0],buffers[2],1,&copy);
            VkMemoryBarrier transfer{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            transfer.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            transfer.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            VK(vkCmdPipelineBarrier)(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     0,1,&transfer,0,nullptr,0,nullptr);
        }
        VK(vkCmdBindPipeline)(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        VK(vkCmdBindDescriptorSets)(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        VK(vkCmdDispatch)(cmd,x,y,1);
        VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        bar.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        VK(vkCmdPipelineBarrier)(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,nullptr,0,nullptr);
        VKCALL(VK(vkEndCommandBuffer)(cmd));
    }
    void run(){launch();join();}
    void launch(){
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
        VKCALL(reset(device,1,&fence));
        VKCALL(submit(queue,1,&si,fence));
    }
    void join(){
        VKCALL(wait(device,1,&fence,VK_TRUE,3000000000ULL));
    }
    ~Gpu(){
        if(device){
            VK(vkDeviceWaitIdle)(device);
            VK(vkDestroyFence)(device,fence,nullptr);
            VK(vkDestroyCommandPool)(device,commands,nullptr);
            VK(vkDestroyPipeline)(device,pipeline,nullptr);
            VK(vkDestroyShaderModule)(device,shader,nullptr);
            VK(vkDestroyPipelineLayout)(device,layout,nullptr);
            VK(vkDestroyDescriptorPool)(device,pool,nullptr);
            VK(vkDestroyDescriptorSetLayout)(device,layouts,nullptr);
            for(unsigned i=0;i<bufferCount;i++){
                if(i<2 && mapped[i])VK(vkUnmapMemory)(device,memory[i]);
                VK(vkDestroyBuffer)(device,buffers[i],nullptr);
                VK(vkFreeMemory)(device,memory[i],nullptr);
            }
            VK(vkDestroyDevice)(device,nullptr);
        }
        if(instance)VK(vkDestroyInstance)(instance,nullptr);
    }
#undef VK
};
