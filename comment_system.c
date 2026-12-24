#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>
#include <ctype.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define MAX_CONTENT_LEN 512
#define MAX_AUTHOR_LEN 64
#define MAX_DEPTH 3
#define INIT_CHILDREN_CAPACITY 4

typedef struct CommentNode {
    int id, likeCount, depth;
    char content[MAX_CONTENT_LEN], author[MAX_AUTHOR_LEN];
    time_t timestamp;
    struct CommentNode *parent, **children;
    int childCount, childCapacity;
} CommentNode;

typedef struct {
    CommentNode **rootComments;
    int rootCount, rootCapacity, nextId;
    CommentNode **byId;  /* 删除后清空对应槽位，编号不复用 */
    int capacity;
} CommentSystem;

void initCommentSystem(CommentSystem *s) {
    memset(s, 0, sizeof *s);
    s->nextId = 1;
}

static int reserve(CommentNode ***a, int *cap, int index) {
    if (index < *cap) return 1;
    if (*cap > INT_MAX/2) return 0;
    int n = *cap ? *cap * 2 : INIT_CHILDREN_CAPACITY;
    if ((size_t)n > (size_t)-1 / sizeof **a) return 0;
    CommentNode **tmp = realloc(*a, (size_t)n * sizeof **a);
    if (!tmp) return 0;
    *a = tmp;
    *cap = n;
    return 1;
}

CommentNode *createCommentNode(int id, const char *content, const char *author) {
    if (!*content || !*author || strlen(content)>=MAX_CONTENT_LEN ||
        strlen(author)>=MAX_AUTHOR_LEN) return NULL;
    CommentNode *p = calloc(1, sizeof *p);
    if (p) {
        p->id = id;
        strcpy(p->content, content);
        strcpy(p->author, author);
        p->timestamp = time(NULL);
    }
    return p;
}

int addReply(CommentNode *parent, CommentNode *p) {
    if (parent->depth >= MAX_DEPTH ||
        !reserve(&parent->children, &parent->childCapacity, parent->childCount)) return 0;
    p->parent = parent;
    p->depth = parent->depth + 1;
    parent->children[parent->childCount++] = p;
    return 1;
}

int addRootComment(CommentSystem *s, CommentNode *p) {
    if (!reserve(&s->rootComments, &s->rootCapacity, s->rootCount)) return 0;
    s->rootComments[s->rootCount++] = p;
    return 1;
}

CommentNode *findCommentById(const CommentSystem *s, int id) {
    return id > 0 && id < s->nextId ? s->byId[id] : NULL;
}

static void printNode(const CommentNode *p) {
    char stamp[32] = "时间未知";
    struct tm *t = localtime(&p->timestamp);
    if (t) strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", t);
    printf("%*s%s#%d %s  %s  赞 %d", p->depth*4, "", p->parent ? "|-- " : "",
           p->id, p->author, stamp, p->likeCount);
    if (p->parent) printf("  回复 #%d", p->parent->id);
    printf("\n%*s%s\n", p->depth*4+4, "", p->content);
}

void displayComment(const CommentNode *p) {
    printNode(p);
    for (int i=0; i<p->childCount; i++) displayComment(p->children[i]);
}

void displayAllComments(const CommentSystem *s) {
    if (!s->rootCount) puts("暂无评论");
    for (int i=0; i<s->rootCount; i++) displayComment(s->rootComments[i]);
}

int findCommentsByAuthor(const CommentNode *p, const char *name) {
    int hits = !strcmp(p->author, name);
    if (hits) printNode(p);
    for (int i=0; i<p->childCount; i++)
        hits += findCommentsByAuthor(p->children[i], name);
    return hits;
}

/* 保持同级评论的发表顺序。 */
static void detach(CommentNode **a, int *count, CommentNode *p) {
    for (int i=0; i<*count; i++) {
        if (a[i] != p) continue;
        --*count;
        for (; i<*count; i++) a[i] = a[i+1];
        a[*count] = NULL;
        return;
    }
}

void removeFromParent(CommentNode *p) {
    CommentNode *q = p->parent;
    if (q) detach(q->children, &q->childCount, p);
    p->parent = NULL;
}

void postOrderTraverse(CommentSystem *s, CommentNode *p) {
    for (int i=0; i<p->childCount; i++) postOrderTraverse(s, p->children[i]);
    s->byId[p->id] = NULL;
    free(p->children);
    free(p);
}

void deleteComment(CommentSystem *s, CommentNode *p) {
    if (p->parent) removeFromParent(p);
    else detach(s->rootComments, &s->rootCount, p);
    postOrderTraverse(s,p);
}

int deleteCommentFromSystem(CommentSystem *s, int id) {
    CommentNode *p = findCommentById(s,id);
    if (!p) return 0;
    deleteComment(s,p);
    return 1;
}

int countAllComments(const CommentNode *p) {
    int n = 1;
    for (int i=0; i<p->childCount; i++) n += countAllComments(p->children[i]);
    return n;
}

int countTotalComments(const CommentSystem *s) {
    int n = 0;
    for (int i=0; i<s->rootCount; i++) n += countAllComments(s->rootComments[i]);
    return n;
}

int getTreeDepth(const CommentNode *p) {
    int max = p->depth;
    for (int i=0; i<p->childCount; i++) {
        int d = getTreeDepth(p->children[i]);
        if (d > max) max = d;
    }
    return max;
}

void likeComment(CommentNode *p) {
    if (p->likeCount < INT_MAX) printf("点赞成功，当前赞数 %d\n", ++p->likeCount);
    else puts("点赞数已达上限");
}

/* 整行读取，超长时丢弃整行，避免残留字符进入下一项。 */
static int line(const char *prompt, char *out, int size) {
    char buf[MAX_CONTENT_LEN+3];
    for (;;) {
        printf("%s",prompt);
        fflush(stdout);
        if (!fgets(buf,sizeof buf,stdin)) return 0;
        if (!strchr(buf,'\n') && !feof(stdin)) {
            int c;
            while ((c=getchar())!='\n' && c!=EOF) {}
            puts("输入过长，请重试");
            continue;
        }
        char *start=buf, *end=buf+strlen(buf);
        while (start<end && isspace((unsigned char)*start)) start++;
        while (end>start && isspace((unsigned char)end[-1])) end--;
        *end=0;
        if (end==start || end-start>=size) {
            printf("请输入 1 至 %d 字节的非空文本\n",size-1);
            continue;
        }
        strcpy(out,start);
        return 1;
    }
}

static int number(const char *hint) {
    char buf[32], *end;
    while (line(hint,buf,sizeof buf)) {
        errno=0;
        long v=strtol(buf,&end,10);
        if (!errno && !*end && v>=0 && v<=INT_MAX) return (int)v;
        puts("请输入有效的非负整数");
    }
    return -1;
}

int inputCommentInfo(char *content, char *author) {
    return line("评论内容：",content,MAX_CONTENT_LEN) &&
           line("作者名称：",author,MAX_AUTHOR_LEN);
}

static void publish(CommentSystem *s, CommentNode *parent) {
    char text[MAX_CONTENT_LEN], author[MAX_AUTHOR_LEN];
    if (parent && parent->depth>=MAX_DEPTH) {
        puts("已达三级回复上限");
        return;
    }
    if (!inputCommentInfo(text,author)) return;
    if (s->nextId==INT_MAX || !reserve(&s->byId,&s->capacity,s->nextId)) {
        puts("无法分配编号");
        return;
    }
    CommentNode *p=createCommentNode(s->nextId,text,author);
    if (!p || !(parent ? addReply(parent,p) : addRootComment(s,p))) {
        free(p);
        puts("发布失败");
        return;
    }
    s->byId[s->nextId++]=p;
    printf("发布成功 #%d\n",p->id);
}

void showMainMenu(void) {
    puts("\n========== 评论系统 ==========\n"
         "1. 添加主评论    2. 添加回复\n3. 显示所有评论  4. 查找评论\n"
         "5. 删除评论      6. 点赞评论\n7. 统计信息      0. 退出程序\n"
         "==============================");
}

void showSearchMenu(void) {
    puts("1. 按 ID 查找    2. 按作者查找    0. 返回");
}

static void search(const CommentSystem *s) {
    showSearchMenu();
    int mode=number("查找方式：");
    if (mode==1) {
        CommentNode *p=findCommentById(s,number("评论 ID："));
        if (p) displayComment(p);
        else puts("未找到评论");
    } else if (mode==2) {
        char name[MAX_AUTHOR_LEN];
        if (!line("作者名称：",name,sizeof name)) return;
        int hits=0;
        for (int i=0;i<s->rootCount;i++)
            hits+=findCommentsByAuthor(s->rootComments[i],name);
        printf("找到 %d 条评论\n",hits);
    } else if (mode>2) puts("无效选项");
}

static void stats(const CommentSystem *s) {
    int n=countTotalComments(s), r=s->rootCount, max=0;
    for (int i=0;i<r;i++) {
        int d=getTreeDepth(s->rootComments[i]);
        if (d>max) max=d;
    }
    printf("总评论数：%d\n主评论数：%d\n平均每主评论回复数：%.2f\n最大回复深度：%d\n",
           n,r,r ? (double)(n-r)/r : 0.0,max);
}

int main(void) {
#ifdef _WIN32
    UINT oldIn=GetConsoleCP(), oldOut=GetConsoleOutputCP();
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    CommentSystem s;
    initCommentSystem(&s);
    while (!feof(stdin) && !ferror(stdin)) {
        showMainMenu();
        int op=number("请选择操作：");
        if (op<=0) break;
        switch (op) {
            case 1: publish(&s,NULL); break;
            case 2: case 6: {
                CommentNode *p=findCommentById(&s,number("目标评论 ID："));
                if (!p) puts("未找到评论");
                else if (op==2) publish(&s,p);
                else likeComment(p);
                break;
            }
            case 3: displayAllComments(&s); break;
            case 4: search(&s); break;
            case 5:
                puts(deleteCommentFromSystem(&s,number("删除该评论和全部回复，输入 ID（0 取消）："))
                     ? "删除成功" : "未删除");
                break;
            case 7: stats(&s); break;
            default: puts("无效选项");
        }
    }
    for (int i=0;i<s.rootCount;i++) postOrderTraverse(&s,s.rootComments[i]);
    free(s.rootComments);
    free(s.byId);
    puts("感谢使用，再见！");
#ifdef _WIN32
    SetConsoleCP(oldIn);
    SetConsoleOutputCP(oldOut);
#endif
    return 0;
}

