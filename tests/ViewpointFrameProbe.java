package viewpoint.upscale;

import java.nio.file.Path;
import org.lwjgl.opengl.GL;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.system.MemoryUtil;
import org.lwjgl.vulkan.VkBufferCreateInfo;
import org.lwjgl.vulkan.VkBufferImageCopy;
import org.lwjgl.vulkan.VkMemoryAllocateInfo;
import org.lwjgl.vulkan.VkMemoryRequirements;
import org.lwjgl.vulkan.VkPhysicalDeviceProperties;
import static org.lwjgl.glfw.GLFW.*;
import static org.lwjgl.opengl.GL45.*;
import static org.lwjgl.vulkan.VK10.*;

/** Checks the original Workshop renderer's shared-image path in a hidden OpenGL context. */
public final class ViewpointFrameProbe {
    private static final int SIZE = 8;
    private static final int BYTES = SIZE * SIZE * 4;
    private static final byte[] COLOR = {31, 104, (byte) 227, (byte) 255};

    public static void main(String[] args) throws Exception {
        var pin = Class.forName("viewpoint.platform.BuildPin").getMethod("supported");
        if (!Boolean.TRUE.equals(pin.invoke(null)))
            throw new IllegalStateException("The original Viewpoint build pin refused the stock runtime");
        var library = VulkanDevice.class.getProtectionDomain().getCodeSource().getLocation();
        if (!Path.of(library.toURI()).toRealPath().equals(Path.of(args[0]).toRealPath()))
            throw new IllegalStateException("Viewpoint classes did not load from the original Workshop archive");
        if (!glfwInit()) throw new IllegalStateException("GLFW could not initialize");
        long window = 0;
        try {
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            window = glfwCreateWindow(32, 32, "Viewpoint image transfer probe", 0, 0);
            if (window == 0) throw new IllegalStateException("GLFW could not create a hidden OpenGL context");
            glfwMakeContextCurrent(window);
            GL.createCapabilities();
            System.out.println("OpenGL " + glGetString(GL_VERSION) + " on " + glGetString(GL_RENDERER));
            try (var vk = VulkanDevice.open(new VulkanDevice.Needs() {});
                 var image = new SharedImage(vk, VK_FORMAT_R8G8B8A8_UNORM, GL_RGBA8, SIZE, SIZE);
                 var crossing = new Crossing(vk);
                 var stack = MemoryStack.stackPush()) {
                var device = VkPhysicalDeviceProperties.calloc(stack);
                vkGetPhysicalDeviceProperties(vk.physical, device);
                System.out.println("Vulkan " + device.deviceNameString());
                transfer(vk, image, crossing, stack);
            }
            GL.setCapabilities(null);
        } finally {
            if (window != 0) glfwDestroyWindow(window);
            glfwTerminate();
        }
    }

    private static void transfer(VulkanDevice vk, SharedImage image, Crossing crossing, MemoryStack stack) {
        var output = stack.mallocLong(1);
        var bufferInfo = VkBufferCreateInfo.calloc(stack).sType$Default().size(BYTES)
                .usage(VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        VulkanDevice.check(vkCreateBuffer(vk.device, bufferInfo, null, output), "vkCreateBuffer");
        long buffer = output.get(0);
        long memory = 0;
        try {
            var requirements = VkMemoryRequirements.calloc(stack);
            vkGetBufferMemoryRequirements(vk.device, buffer, requirements);
            var allocation = VkMemoryAllocateInfo.calloc(stack).sType$Default()
                    .allocationSize(requirements.size()).memoryTypeIndex(vk.memoryType(
                            requirements.memoryTypeBits(),
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
            VulkanDevice.check(vkAllocateMemory(vk.device, allocation, null, output), "vkAllocateMemory");
            memory = output.get(0);
            VulkanDevice.check(vkBindBufferMemory(vk.device, buffer, memory, 0), "vkBindBufferMemory");
            glClearTexImage(image.texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, stack.bytes(COLOR));
            int error = glGetError();
            if (error != GL_NO_ERROR)
                throw new IllegalStateException("OpenGL could not fill shared image, error " + Integer.toHexString(error));
            crossing.handOver(image);
            var command = vk.begin();
            crossing.acquire(command, image);
            var regions = VkBufferImageCopy.calloc(1, stack);
            regions.get(0).imageSubresource().aspectMask(VK_IMAGE_ASPECT_COLOR_BIT).layerCount(1);
            regions.get(0).imageExtent().set(SIZE, SIZE, 1);
            vkCmdCopyImageToBuffer(command, image.image, VK_IMAGE_LAYOUT_GENERAL, buffer, regions);
            crossing.release(command, image);
            crossing.submit(command);
            crossing.takeBack(image);
            glFinish();
            vk.idle();
            var mapped = stack.mallocPointer(1);
            VulkanDevice.check(vkMapMemory(vk.device, memory, 0, BYTES, 0, mapped), "vkMapMemory");
            try {
                var pixels = MemoryUtil.memByteBuffer(mapped.get(0), BYTES);
                for (int i = 0; i < BYTES; i++) {
                    if (pixels.get(i) != COLOR[i % 4])
                        throw new IllegalStateException("Vulkan received a different pixel at byte " + i);
                }
            } finally {
                vkUnmapMemory(vk.device, memory);
            }
            System.out.println("64 pixels passed from OpenGL to Vulkan using Viewpoint's original shared image.");
        } finally {
            vk.idle();
            vkDestroyBuffer(vk.device, buffer, null);
            if (memory != 0) vkFreeMemory(vk.device, memory, null);
        }
    }
}
