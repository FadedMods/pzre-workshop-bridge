#![no_std]

// The existing bridge resolves these pointers against the fork's item table
// and owns the pending edit transaction. These functions run its data access.

#[no_mangle]
pub unsafe extern "C" fn pzre_rust_read_item_weight(field: *const f32) -> f32 {
    unsafe { field.read() }
}

#[no_mangle]
pub unsafe extern "C" fn pzre_rust_commit_item_weight(field: *mut f32, weight: f32) {
    unsafe { field.write(weight) }
}
