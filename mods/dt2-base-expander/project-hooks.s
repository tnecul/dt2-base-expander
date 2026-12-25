/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Base Expander: project-created and pattern-loader entries.
 *
 * The project-created hook resets the block registry after the stock 128
 * patterns exist. The loader and pattern-init wrappers replay the displaced
 * stock instructions around the generic block lifecycle. Official core 1.2
 * owns project and kit data persistence, so no project-loaded or kit-data
 * hooks are added here. */
        .equ    ACTIVE_PROJECT,0x41776c9c
        .text
        .globl  core_project_created
        .globl  core_pattern_loader_pre_entry
        .globl  core_pattern_loader_post_entry
        .globl  core_pattern_init_entry
        .globl  core_pattern_init_return

/* Stock project-created hook: create/reset the block registry on a new
 * project, keeping the displaced stock clear. */
core_project_created:
        moveal  %d2,%a0
        cmpal   #ACTIVE_PROJECT,%a0
        bne.s   2f
        clrl    %a0@(8)
        movel   %a0,-(%sp)
        jsr     core_blocks_project_reset
        jsr     core_blocks_init_all
        movel   (%sp)+,%a0
        rts
2:      clrl    %a0@(8)
        rts

core_pattern_loader_pre_entry:
        jsr     0x40136388
        move.l  %d2,-(%sp)
        move.l  %a2,-(%sp)
        move.l  %a2,-(%sp)
        jsr     core_blocks_loader_pre
        addq.l  #4,%sp
        move.l  (%sp)+,%a2
        move.l  (%sp)+,%d2
        move.l  %a2,%d2
        jmp     0x400dc466

core_pattern_loader_post_entry:
        addq.l  #8,%sp
        move.l  %d0,-(%sp)
        move.l  %d3,-(%sp)
        jsr     core_blocks_loader_post
        addq.l  #4,%sp
        move.l  (%sp)+,%d0
        tst.b   %d0
        beq.s   1f
        jmp     0x400dc7c0
1:      jmp     0x400dc7b6

core_pattern_init_entry:
        move.l  4(%sp),-(%sp)
        lea     core_pattern_init_return,%a0
        move.l  %a0,-(%sp)
        move.l  %a2,-(%sp)
        move.l  #0x2000,%d0
        jmp     0x400e5ce4

core_pattern_init_return:
        move.l  (%sp),%a0
        lea     -24(%sp),%sp
        movem.l %d0-%d2/%a0-%a2,(%sp)
        suba.l  #0x6a50,%a0
        move.l  %a0,-(%sp)
        jsr     core_blocks_pattern_init
        addq.l  #4,%sp
        movem.l (%sp),%d0-%d2/%a0-%a2
        lea     24(%sp),%sp
        addq.l  #4,%sp
        rts
