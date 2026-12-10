#ifndef _KSHIM_LIST_H
#define _KSHIM_LIST_H
/* imgverify shim for <linux/list.h>: the small doubly-linked list subset that
 * init/initramfs.c uses (dir_list for deferred directory utime). Faithful to
 * the kernel's circular list semantics. */
#include <linux/kernel.h>
struct list_head { struct list_head *next, *prev; };
#define LIST_HEAD_INIT(name) { &(name), &(name) }
#define LIST_HEAD(name) struct list_head name = LIST_HEAD_INIT(name)
static inline void INIT_LIST_HEAD(struct list_head *l){ l->next=l; l->prev=l; }
static inline void __list_add(struct list_head *n, struct list_head *p, struct list_head *x){ x->prev=n; n->next=x; n->prev=p; p->next=n; }
static inline void list_add(struct list_head *n, struct list_head *h){ __list_add(n,h,h->next); }
static inline void list_add_tail(struct list_head *n, struct list_head *h){ __list_add(n,h->prev,h); }
static inline void list_del(struct list_head *e){ e->next->prev=e->prev; e->prev->next=e->next; e->next=e->prev=0; }
#define list_entry(ptr, type, member) container_of(ptr, type, member)
#define list_for_each_entry_safe(pos, n, head, member) \
    for (pos = list_entry((head)->next, typeof(*pos), member), \
         n   = list_entry(pos->member.next, typeof(*pos), member); \
         &pos->member != (head); \
         pos = n, n = list_entry(n->member.next, typeof(*n), member))
#endif
