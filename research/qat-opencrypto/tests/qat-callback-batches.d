#pragma D option quiet
dtrace:::BEGIN { self->response_start=0; self->callbacks=0; self->last_callback=0; }
fbt:qat_common:adf_response_handler:entry /self->response_start/ {
    @callback_batches[cpu]=quantize(self->callbacks);
    @batch_max[cpu]=max(self->callbacks);
    @completed_batches[cpu]=count();
}
fbt:qat_common:adf_response_handler:entry /self->response_start && self->callbacks/ {
    @span_ns[cpu]=quantize(self->last_callback-self->response_start);
    @span_max_ns[cpu]=max(self->last_callback-self->response_start);
}
fbt:qat_common:adf_response_handler:entry {
    self->response_start=timestamp; self->callbacks=0;
    @handler_entries[cpu]=count();
}
fbt:qat:symDpCallback:entry /self->response_start/ {
    self->callbacks++; self->last_callback=timestamp; @callbacks[cpu]=count();
}
fbt:kernel:netisr_queue_src:return /arg1 != 0/ {
    @queue_errors[cpu,arg1]=count();
}
profile-199 /arg0 != 0/ { @cpu_stacks[execname,stack(10)]=count(); }
tick-5s { exit(0); }
END {
    printf("HANDLER_TO_LAST_CALLBACK_NS\n"); printa(@span_ns);
    printf("HANDLER_TO_LAST_CALLBACK_MAX_NS\n"); printa(@span_max_ns);
    printf("HANDLER_ENTRIES\n"); printa(@handler_entries);
    printf("COMPLETED_BATCH_GROUPS\n"); printa(@completed_batches);
    printf("CALLBACK_BATCHES\n"); printa(@callback_batches);
    printf("BATCH_MAX\n"); printa(@batch_max);
    printf("CALLBACKS\n"); printa(@callbacks);
    printf("QUEUE_ERRORS\n"); printa(@queue_errors);
    printf("CPU_STACKS_TOP30\n"); trunc(@cpu_stacks,30); printa(@cpu_stacks);
}
