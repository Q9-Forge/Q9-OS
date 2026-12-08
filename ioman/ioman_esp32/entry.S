.text
.balign 4
.global mod_entry
mod_entry:
    j q9iox_init
.balign 4
.global q9iox_service_entry
q9iox_service_entry:
    j q9iox_service
