plugins {
    `java-library`
}

dependencies {
    api(project(":loader-api"))
    implementation("com.google.code.gson:gson:2.11.0")
    implementation("org.ow2.asm:asm:9.8")
    implementation("org.ow2.asm:asm-tree:9.8")
    implementation("org.ow2.asm:asm-commons:9.8")
    implementation("net.bytebuddy:byte-buddy:1.18.8")
    implementation(project(":loader-transform"))
    implementation(project(":loader-mixin"))
}

tasks.processResources {
    from(rootProject.layout.projectDirectory.dir("example-hybrid-pz-mod/FadedJavaLoaderBridge/42/media/lua")) {
        include("shared/FadedJavaLoaderBridge/FJLBridge_Shared.lua")
        include("client/FadedJavaLoaderBridge/FJLBridge_SelectionGuard.lua")
        into("fjl-runtime-lua")
    }
}
