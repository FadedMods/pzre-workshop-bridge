plugins {
    `java-library`
}

dependencies {
    api(project(":loader-api"))
    implementation("org.ow2.asm:asm:9.8")
    implementation("org.ow2.asm:asm-tree:9.8")
    implementation("org.ow2.asm:asm-commons:9.8")
    implementation("org.ow2.asm:asm-util:9.8")
    implementation("com.google.code.gson:gson:2.11.0")
}
