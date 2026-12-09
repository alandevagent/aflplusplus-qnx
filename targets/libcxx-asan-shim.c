/* Toolchain compatibility workaround for ASan C++ builds with QNX SDP 8.0. In our setup,
 * programs that use std::deque needed two ASan container hooks at link time. These no-op
 * versions let them link: deque memory is then not annotated (no container-overflow reports
 * for deques), and every other ASan check, including std::vector annotations, is unchanged.
 * Link this into ASan C++ builds. */
void __sanitizer_annotate_double_ended_contiguous_container(const void *storage_beg,
                                                            const void *storage_end,
                                                            const void *old_container_beg,
                                                            const void *old_container_end,
                                                            const void *new_container_beg,
                                                            const void *new_container_end) {
  (void)storage_beg; (void)storage_end; (void)old_container_beg;
  (void)old_container_end; (void)new_container_beg; (void)new_container_end;
}

int __sanitizer_verify_double_ended_contiguous_container(const void *storage_beg,
                                                         const void *container_beg,
                                                         const void *container_end,
                                                         const void *storage_end) {
  (void)storage_beg; (void)container_beg; (void)container_end; (void)storage_end;
  return 1;
}
