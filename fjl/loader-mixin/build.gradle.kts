plugins {
    `java-library`
}

dependencies {
    api(project(":loader-api"))
    implementation(project(":loader-transform"))
    implementation("net.fabricmc:sponge-mixin:0.17.3+mixin.0.8.7")
    implementation("com.google.code.gson:gson:2.11.0")
    implementation("org.ow2.asm:asm:9.8")
    implementation("org.ow2.asm:asm-tree:9.8")
}

