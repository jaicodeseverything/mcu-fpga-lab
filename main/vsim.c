#include "vsim.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

enum { IN=1, OUT, WIRE };
enum { REF=1, LIT, INV, LNOT, AND, XOR, OR, ADD, SUB, EQ, NE, LT, GT, LE, GE, MUX, SLICE, CAST,
       MUL, DIV, MOD, SHL, SHR, LAND, LOR, XNOR, NEG, REDAND, REDOR, REDXOR,
       REDNAND, REDNOR, REDXNOR, CONCAT, POW, MEMREAD, BITSEL };
typedef struct design design;
typedef struct { vs_circuit *c; const char *p, *at, *origin; char tok[VS_NAME]; int line, bad, block_id, comb, edge, edge2; const design *design; int level; } parser;
#define MAX_MODULES 24
#define MAX_HIERARCHY 8
struct design { const char *origin, *start[MAX_MODULES]; char name[MAX_MODULES][VS_NAME]; int line[MAX_MODULES], count; };
static int compile_module(vs_circuit *c,const design *d,int index,int level);
static int unresolved_signal(const vs_circuit *c);
static uint32_t mask(int w) { return w>=32?UINT32_MAX:((UINT32_C(1)<<w)-1); }
static void fail(parser *p,const char *msg) {
    if(!p->bad) {
        const char *at=p->at?p->at:p->p, *start=at;
        while(p->origin && start>p->origin && start[-1]!='\n') start--;
        size_t column=(size_t)(at-start)+1;
        snprintf(p->c->error,sizeof(p->c->error),"Line %d, column %zu: %s (near '%s')",
                 p->line,column,msg,p->tok[0]?p->tok:"EOF");
    }
    p->bad=1;
}
static void next(parser *p) {
    const char *s=p->p;
    for(;;) {
        while(isspace((unsigned char)*s)) {if(*s=='\n') p->line++; s++;}
        if(s[0]=='/' && s[1]=='/') {while(*s && *s!='\n') s++; continue;}
        if(s[0]=='/' && s[1]=='*') {
            s+=2; while(*s && !(s[0]=='*' && s[1]=='/')) {if(*s=='\n') p->line++; s++;}
            if(!*s) {p->p=s; strcpy(p->tok,"EOF"); fail(p,"Unclosed comment"); return;}
            s+=2; continue;
        }
        break;
    }
    const char *start=s;
    p->at=start;
    if(isalpha((unsigned char)*s)||*s=='_') {
        do {s++;} while(isalnum((unsigned char)*s)||*s=='_'||*s=='$');
    } else if(*s=='"') {
        s++;
        while(*s && *s!='"') { if(*s=='\\' && s[1]) s++; if(*s=='\n') p->line++; s++; }
        if(*s!='"') {p->p=s; strcpy(p->tok,"EOF"); fail(p,"Unclosed string"); return;}
        s++;
        size_t len=(size_t)(s-start);
        if(len>=sizeof(p->tok)) len=sizeof(p->tok)-1;
        memcpy(p->tok,start,len); p->tok[len]=0; p->p=s; return;
    } else if(isdigit((unsigned char)*s)) {
        while(isalnum((unsigned char)*s)||*s=='_'||*s=='\'') s++;
    } else if(*s) {
        if((s[0]=='<' || s[0]=='>') && s[1]==s[0] && s[2]==s[0]) s+=3;
        else if((s[0]=='='||s[0]=='!'||s[0]=='<'||s[0]=='>') && s[1]=='=') s+=2;
        else if((s[0]=='<' && s[1]=='<') || (s[0]=='>' && s[1]=='>') ||
                (s[0]=='&' && s[1]=='&') || (s[0]=='|' && s[1]=='|') ||
                (s[0]=='*' && s[1]=='*') || (s[0]=='~' && strchr("&|^",s[1]) && s[1]) ||
                (s[0]=='^' && s[1]=='~')) s+=2;
        else s++;
    }
    size_t n=(size_t)(s-start);
    if(n>=sizeof(p->tok)) {n=sizeof(p->tok)-1; memcpy(p->tok,start,n); p->tok[n]=0; fail(p,"Token too long");}
    else {memcpy(p->tok,start,n); p->tok[n]=0;}
    p->p=s;
}
static int is(parser *p,const char *s) {return !strcmp(p->tok,s);}
static int take(parser *p,const char *s) {if(!is(p,s)) return 0; next(p); return 1;}
static void need(parser *p,const char *s) {
    if(!take(p,s)) {
        char msg[64]; snprintf(msg,sizeof(msg),"Expected '%.40s'",s); fail(p,msg);
    }
}
static int ident(parser *p) {return isalpha((unsigned char)p->tok[0])||p->tok[0]=='_';}
static int find(parser *p,const char *s) {
    for(int i=0;i<p->c->ns;i++) if(!strcmp(p->c->signals[i].name,s)) return i;
    return -1;
}
static int memory_id(const parser *p,const char *name) {
    for(int i=0;i<p->c->nmem;i++) if(!strcmp(p->c->memories[i].name,name)) return i;
    return -1;
}
static int decimal(parser *p) {
    unsigned long v=0;
    if(!p->tok[0]) {fail(p,"Expected decimal number"); return 0;}
    for(const char *s=p->tok;*s;s++) {
        if(!isdigit((unsigned char)*s) || v>1000) {fail(p,"Invalid decimal number"); return 0;}
        v=v*10+(*s-'0');
    }
    next(p); return (int)v;
}
static int range(parser *p) {
    if(!take(p,"[")) return 1;
    int hi=decimal(p); need(p,":"); int lo=decimal(p); need(p,"]");
    if(lo!=0 || hi<0 || hi>=32) {fail(p,"Use [N:0] with N at most 31"); return 1;}
    return hi+1;
}
static void declare(parser *p,int kind,int width,int is_reg) {
    if(!ident(p)) {fail(p,"Expected signal name"); return;}
    int i=find(p,p->tok);
    if(i>=0) {
        if(p->c->signals[i].kind) {
            if(is_reg && kind==WIRE && p->c->signals[i].kind==OUT &&
               !p->c->signals[i].is_reg && p->c->signals[i].width==width) {
                p->c->signals[i].is_reg=1; next(p); return;
            }
            fail(p,"Duplicate declaration"); return;
        }
        p->c->signals[i].kind=kind; p->c->signals[i].width=width; p->c->signals[i].is_reg=is_reg;
    } else {
        if(p->c->ns>=VS_MAX_SIGNALS) {fail(p,"Too many signals"); return;}
        i=p->c->ns++;
        strcpy(p->c->signals[i].name,p->tok);
        p->c->signals[i].kind=kind; p->c->signals[i].width=width; p->c->signals[i].root=-1; p->c->signals[i].is_reg=is_reg;
    }
    next(p);
}
static int addnode(parser *p,int op,int a,int b,int c,int w,uint32_t v) {
    if(p->c->nn>=VS_MAX_NODES) {fail(p,"Expression too large"); return -1;}
    int n=p->c->nn++; p->c->nodes[n]=(vs_node){op,a,b,c,w,v}; return n;
}
static int gate_kind(const char *s) {
    if(!strcmp(s,"and")) return 1;
    if(!strcmp(s,"nand")) return 2;
    if(!strcmp(s,"or")) return 3;
    if(!strcmp(s,"nor")) return 4;
    if(!strcmp(s,"xor")) return 5;
    if(!strcmp(s,"xnor")) return 6;
    if(!strcmp(s,"buf")) return 7;
    if(!strcmp(s,"not")) return 8;
    return 0;
}
static int gate_primitive(parser *p,int g) {
    next(p); // consume gate keyword
    if(ident(p)) next(p); // optional instance name
    need(p,"(");
    int out=find(p,p->tok);
    if(out<0 || p->c->signals[out].kind==IN || p->c->signals[out].is_reg ||
       !p->c->signals[out].kind || p->c->signals[out].root>=0) {
        fail(p,"Invalid or multiply driven gate output"); return -1;
    }
    int w=p->c->signals[out].width;
    next(p); need(p,",");
    int in=find(p,p->tok);
    if(in<0) {fail(p,"Undeclared gate input"); return -1;}
    int acc=addnode(p,REF,in,0,0,p->c->signals[in].width,0);
    next(p);
    if(g>=7) {
        if(take(p,",")) {fail(p,"buf/not accept a single input"); return -1;}
        need(p,")"); need(p,";");
        if(g==8) acc=addnode(p,INV,acc,0,0,w,0);
    } else {
        int op=(g==1||g==2)?AND:(g==3||g==4)?OR:XOR;
        int count=1;
        while(take(p,",")) {
            int nxt=find(p,p->tok);
            if(nxt<0) {fail(p,"Undeclared gate input"); return -1;}
            int rhs=addnode(p,REF,nxt,0,0,p->c->signals[nxt].width,0);
            acc=addnode(p,op,acc,rhs,0,w,0);
            count++; next(p);
        }
        if(count<2) {fail(p,"Logic gate requires at least two inputs"); return -1;}
        need(p,")"); need(p,";");
        if(g==2||g==4||g==6) acc=addnode(p,INV,acc,0,0,w,0);
    }
    if(p->bad) return -1;
    p->c->signals[out].root=acc;
    return 0;
}
// Convert the just-declared reg into a bank of independently stored words.
static void declare_memory(parser *p,int first) {
    int hi=decimal(p); need(p,":"); int lo=decimal(p); need(p,"]");
    if(p->bad) return;
    vs_signal original=p->c->signals[first];
    if(!original.is_reg || original.kind!=WIRE || (hi!=0 && lo!=0) ||
       hi<0 || lo<0 || hi+lo>=32 || p->c->nmem>=VS_MAX_MEMORIES) {
        fail(p,"Use a reg array with at most 32 words and one zero bound"); return;
    }
    int depth=hi+lo+1;
    if(p->c->ns+depth-1>VS_MAX_SIGNALS) {fail(p,"Memory exceeds signal limit"); return;}
    vs_memory *m=&p->c->memories[p->c->nmem++];
    strcpy(m->name,original.name); m->base=first; m->depth=depth; m->width=original.width;
    for(int word=0;word<depth;word++) {
        int i=word? p->c->ns++ : first;
        p->c->signals[i]=original;
        int n=snprintf(p->c->signals[i].name,VS_NAME,"%s[%d]",m->name,word);
        if(n<0 || n>=VS_NAME) {fail(p,"Memory name too long"); return;}
        vs_signal *s=&p->c->signals[i];
        s->sequential=1; s->driver=0;
        s->root=addnode(p,REF,i,0,0,s->width,0);
        p->c->seq_count++;
    }
}
static int width(parser *p,int n) {return n<0?1:p->c->nodes[n].width;}
static int maxw(int a,int b) {return a>b?a:b;}
static int literal(parser *p) {
    char buf[VS_NAME]; strcpy(buf,p->tok);
    char *quote=strchr(buf,'\''); int w=32, base=10; char *digits=buf;
    if(quote) {
        *quote=0; char *end=NULL; unsigned long z=strtoul(buf,&end,10);
        if(!*buf || *end || z<1 || z>32) {fail(p,"Invalid literal width"); return -1;}
        w=(int)z; char ch=tolower((unsigned char)quote[1]);
        base=ch=='b'?2:ch=='h'?16:ch=='d'?10:0; digits=quote+2;
        if(!base) {fail(p,"Use binary, decimal or hex literal"); return -1;}
    }
    char cleaned[VS_NAME]; int k=0;
    for(char *s=digits;*s;s++) if(*s!='_') cleaned[k++]=*s;
    cleaned[k]=0;
    errno=0; char *end=NULL; unsigned long long v=strtoull(cleaned,&end,base);
    if(!k || *end || errno || v>UINT32_MAX) {fail(p,"Invalid or unsupported literal"); return -1;}
    next(p); return addnode(p,LIT,0,0,0,w,(uint32_t)v&mask(w));
}
static int expr(parser *p,int min,int depth);
static int atom(parser *p,int depth) {
    if(depth>32) {fail(p,"Expression nested too deeply"); return -1;}
    if(is(p,"~")||is(p,"!")||is(p,"-")||is(p,"+")||is(p,"&")||is(p,"|")||
       is(p,"^")||is(p,"~&")||is(p,"~|")||is(p,"~^")||is(p,"^~")) {
        int op=is(p,"~")?INV:is(p,"!")?LNOT:is(p,"-")?NEG:is(p,"+")?0:
               is(p,"&")?REDAND:is(p,"|")?REDOR:is(p,"^")?REDXOR:
               is(p,"~&")?REDNAND:is(p,"~|")?REDNOR:REDXNOR;
        next(p); int a=atom(p,depth+1);
        return op?addnode(p,op,a,0,0,(op==LNOT || op>=REDAND)?1:width(p,a),0):a;
    }
    if(take(p,"{")) {
        int a=expr(p,1,depth+1);
        while(!p->bad && take(p,",")) {
            int b=expr(p,1,depth+1), w=width(p,a)+width(p,b);
            if(w>32) {fail(p,"Concatenation exceeds 32 bits"); return -1;}
            a=addnode(p,CONCAT,a,b,0,w,0);
        }
        need(p,"}"); return a;
    }
    if(take(p,"(")) {int a=expr(p,1,depth+1); need(p,")"); return a;}
    if(isdigit((unsigned char)p->tok[0])) return literal(p);
    if(ident(p)) {
        int mem=memory_id(p,p->tok);
        if(mem>=0) {
            vs_memory m=p->c->memories[mem]; next(p); need(p,"[");
            int index=expr(p,1,depth+1); need(p,"]");
            return addnode(p,MEMREAD,index,m.base,m.depth,m.width,0);
        }
        int i=find(p,p->tok);
        if(i<0 || !p->c->signals[i].kind) {fail(p,"Unknown signal"); return -1;}
        int w=p->c->signals[i].width; next(p);
        int n=(p->comb && p->c->signals[i].driver==p->block_id &&
               p->c->signals[i].root>=0) ?
               addnode(p,CAST,p->c->signals[i].root,0,0,w,0) :
               addnode(p,REF,i,0,0,w,0);
        if(take(p,"[")) {
            int index=expr(p,1,depth+1);
            if(take(p,":")) {
                if(index<0 || p->c->nodes[index].op!=LIT) {fail(p,"Part select bounds must be constants"); return -1;}
                int hi=(int)p->c->nodes[index].value, lo=decimal(p);
                need(p,"]");
                if(lo<0 || hi<lo || hi>=w) {fail(p,"Invalid bit select"); return -1;}
                n=addnode(p,SLICE,n,lo,0,hi-lo+1,0);
            } else {
                need(p,"]");
                if(index>=0 && p->c->nodes[index].op==LIT && p->c->nodes[index].value>=(unsigned)w) {
                    fail(p,"Invalid bit select"); return -1;
                }
                n=addnode(p,BITSEL,n,index,0,1,0);
            }
        }
        return n;
    }
    fail(p,"Expected expression"); return -1;
}
static int operator(parser *p,int *op) {
    static const struct {const char *name; int op, prec;} table[]={
        {"||",LOR,1},{"&&",LAND,2},{"|",OR,3},{"^",XOR,4},{"^~",XNOR,4},{"~^",XNOR,4},
        {"&",AND,5},{"==",EQ,6},{"!=",NE,6},{"<",LT,7},{">",GT,7},{"<=",LE,7},{">=",GE,7},
        {"<<",SHL,8},{">>",SHR,8},{"<<<",SHL,8},{">>>",SHR,8},
        {"+",ADD,9},{"-",SUB,9},{"*",MUL,10},{"/",DIV,10},{"%",MOD,10},{"**",POW,11}
    };
    for(size_t i=0;i<sizeof(table)/sizeof(table[0]);i++)
        if(is(p,table[i].name)) {*op=table[i].op; return table[i].prec+1;}
    return 0;
}
static int expr(parser *p,int min,int depth) {
    if(depth>32) {fail(p,"Expression nested too deeply"); return -1;}
    int a=atom(p,depth);
    while(!p->bad) {
        int op=0, pr=operator(p,&op);
        if(pr<min) break;
        next(p); int b=expr(p,op==POW?pr:pr+1,depth+1);
        int w=(op>=EQ && op<=GE) || op==LAND || op==LOR ? 1 :
              (op==SHL || op==SHR || op==POW) ? width(p,a) : maxw(width(p,a),width(p,b));
        a=addnode(p,op,a,b,0,w,0);
    }
    if(min==1 && !p->bad && take(p,"?")) {
        int b=expr(p,1,depth+1); need(p,":"); int c=expr(p,1,depth+1);
        a=addnode(p,MUX,a,b,c,maxw(width(p,b),width(p,c)),0);
    }
    return a;
}
// Compile procedural control flow into next-state muxes. RHS references always
// read the pre-edge state, as required for nonblocking assignments.
static int guard_and(parser *p,int a,int b) {
    if(a<0) return b;
    int zero=addnode(p,LIT,0,0,0,1,0);
    return addnode(p,MUX,a,b,zero,maxw(1,width(p,b)),0);
}
static int negated(parser *p,int a) {return addnode(p,LNOT,a,0,0,1,0);}
static void statement(parser *p,int guard,int depth) {
    if(p->bad) return;
    if(depth>16) {fail(p,"Statement nesting too deep"); return;}
    if(take(p,";")) return;
    if(take(p,"begin")) {
        while(!p->bad && p->tok[0] && !is(p,"end")) statement(p,guard,depth+1);
        need(p,"end"); return;
    }
    if(take(p,"if")) {
        need(p,"("); int cond=expr(p,1,0); need(p,")");
        int yes=guard_and(p,guard,cond);
        statement(p,yes,depth+1);
        if(take(p,"else")) {
            int no=guard_and(p,guard,negated(p,cond));
            statement(p,no,depth+1);
        }
        return;
    }
    if(take(p,"case")) {
        need(p,"("); int selector=expr(p,1,0); need(p,")");
        int matched=-1, seen_default=0;
        while(!p->bad && p->tok[0] && !is(p,"endcase")) {
            if(seen_default) {fail(p,"Default must be the last case item"); return;}
            if(take(p,"default")) {
                seen_default=1; need(p,":");
                int g=matched<0?guard:guard_and(p,guard,negated(p,matched));
                statement(p,g,depth+1);
            } else {
                int match=-1;
                do {
                    if(!isdigit((unsigned char)p->tok[0])) {fail(p,"Case labels must be numeric literals"); return;}
                    int label=literal(p);
                    int eq=addnode(p,EQ,selector,label,0,1,0);
                    match=match<0?eq:addnode(p,OR,match,eq,0,1,0);
                } while(!p->bad && take(p,","));
                need(p,":");
                int g=match;
                if(matched>=0) g=guard_and(p,negated(p,matched),g);
                g=guard_and(p,guard,g);
                statement(p,g,depth+1);
                matched=matched<0?match:addnode(p,OR,matched,match,0,1,0);
            }
        }
        need(p,"endcase"); return;
    }
    int mem=memory_id(p,p->tok);
    if(mem>=0) {
        if(p->comb) {fail(p,"Memory writes must use a clocked block"); return;}
        vs_memory m=p->c->memories[mem]; next(p); need(p,"[");
        int index=expr(p,1,0); need(p,"]"); need(p,"<=");
        int rhs=expr(p,1,0); need(p,";");
        if(p->bad) return;
        for(int word=0;word<m.depth && !p->bad;word++) {
            int i=m.base+word; vs_signal *sig=&p->c->signals[i];
            if(sig->driver && sig->driver!=p->block_id) {fail(p,"Memory written by multiple blocks"); return;}
            int address=addnode(p,LIT,0,0,0,32,(uint32_t)word);
            int match=addnode(p,EQ,index,address,0,1,0);
            int enabled=guard_and(p,guard,match);
            sig->root=addnode(p,MUX,enabled,rhs,sig->root,m.width,0);
            sig->driver=p->block_id; sig->edge=p->edge; sig->edge2=p->edge2;
        }
        return;
    }
    int i=find(p,p->tok);
    if(i<0 || !p->c->signals[i].is_reg || p->c->signals[i].kind==IN ||
       (p->c->signals[i].root>=0 && p->c->signals[i].driver!=p->block_id)) {
        fail(p,"Expected a reg driven by this clocked block"); return;
    }
    vs_signal *sig=&p->c->signals[i];
    next(p); need(p,p->comb?"=":"<="); int rhs=expr(p,1,0); need(p,";");
    if(p->bad) return;
    if(guard>=0) {
        int old=sig->root;
        if(old<0 && p->comb) {
            fail(p,"Give combinational reg a default before conditional assignment"); return;
        }
        if(old<0) old=addnode(p,REF,i,0,0,sig->width,0);
        rhs=addnode(p,MUX,guard,rhs,old,maxw(width(p,rhs),width(p,old)),0);
    }
    if(!p->comb && !sig->sequential) p->c->seq_count++;
    sig->root=rhs; sig->sequential=!p->comb; sig->driver=p->block_id;
    if(!p->comb) {sig->edge=p->edge; sig->edge2=p->edge2;}
}

static int unary_op(int op) {
    return op==INV || op==LNOT || op==SLICE || op==CAST || op==NEG ||
           (op>=REDAND && op<=REDXNOR);
}
// Elaborate a child into the parent's signal and expression tables.
static int instance(parser *p) {
    int mod=-1;
    for(int i=0;i<p->design->count;i++)
        if(!strcmp(p->tok,p->design->name[i])) {mod=i; break;}
    if(mod<0) {fail(p,"Unknown module or unsupported statement"); return -1;}
    if(p->level>=MAX_HIERARCHY) {fail(p,"Recursive or excessive module hierarchy"); return -1;}
    next(p);
    if(!ident(p)) {fail(p,"Expected instance name"); return -1;}
    char instance_name[VS_NAME]; strcpy(instance_name,p->tok); next(p);
    need(p,"(");
    vs_circuit *child=calloc(1,sizeof(*child));
    if(!child) {fail(p,"Not enough memory for module"); return -1;}
    if(compile_module(child,p->design,mod,p->level+1)) {
        if(!p->bad) snprintf(p->c->error,sizeof(p->c->error),"In instance %.24s: %.120s",instance_name,child->error);
        p->bad=1; free(child); return -1;
    }
    int connection[VS_MAX_SIGNALS], connected[VS_MAX_SIGNALS]={0}, map[VS_MAX_SIGNALS];
    for(int i=0;i<child->ns;i++) connection[i]=-1;
    if(!is(p,")")) do {
        need(p,"."); int port=-1;
        for(int i=0;i<child->ns;i++)
            if((child->signals[i].kind==IN || child->signals[i].kind==OUT) &&
               !strcmp(p->tok,child->signals[i].name)) {port=i; break;}
        if(port<0 || connected[port]) {fail(p,"Unknown or duplicate module port"); break;}
        connected[port]=1; next(p); need(p,"(");
        if(child->signals[port].kind==IN) connection[port]=expr(p,1,0);
        else {
            int target=find(p,p->tok);
            if(target<0 || p->c->signals[target].kind==IN || p->c->signals[target].is_reg ||
               p->c->signals[target].root>=0) {fail(p,"Output port needs an undriven wire or output"); break;}
            connection[port]=target; next(p);
        }
        need(p,")");
    } while(!p->bad && take(p,","));
    need(p,")"); need(p,";");
    for(int i=0;i<child->ns && !p->bad;i++)
        if(child->signals[i].kind!=WIRE && !connected[i]) {
            char msg[64]; snprintf(msg,sizeof(msg),"Missing connection for port %.31s",child->signals[i].name);
            fail(p,msg);
        }
    if(!p->bad && (p->c->ns+child->ns>VS_MAX_SIGNALS ||
                   p->c->nn+child->nn+child->ns>VS_MAX_NODES)) fail(p,"Elaborated design exceeds limits");
    if(!p->bad && p->c->clock<0 && child->clock>=0) {
        int n=connection[child->clock];
        if(n>=0 && p->c->nodes[n].op==REF && p->c->signals[p->c->nodes[n].a].kind==IN)
            p->c->clock=p->c->nodes[n].a;
    }
    if(!p->bad) {
        int base=p->c->nn;
        for(int i=0;i<child->ns;i++) {
            char name[VS_NAME];
            int len=snprintf(name,sizeof(name),"%s.%s",instance_name,child->signals[i].name);
            if(len<0 || len>=(int)sizeof(name) || find(p,name)>=0) {fail(p,"Duplicate or excessive hierarchical name"); break;}
            int j=p->c->ns++; map[i]=j;
            p->c->signals[j]=child->signals[i];
            strcpy(p->c->signals[j].name,name);
            p->c->signals[j].kind=WIRE;
            p->c->signals[j].driver=0;
        }
        if(!p->bad) {
            for(int i=0;i<child->nn;i++) {
                vs_node n=child->nodes[i];
                if(n.op==REF) n.a=map[n.a];
                else if(n.op!=LIT) {
                    n.a+=base;
                    if(n.op==MEMREAD) n.b=map[n.b];
                    else if(!unary_op(n.op)) n.b+=base;
                    if(n.op==MUX) n.c+=base;
                }
                p->c->nodes[p->c->nn++]=n;
            }
            for(int i=0;i<child->ns;i++) {
                vs_signal *s=&p->c->signals[map[i]];
                if(child->signals[i].kind==IN) s->root=connection[i];
                else if(s->root>=0) s->root+=base;
                if(s->edge) s->edge=(s->edge>0?1:-1)*(map[abs(s->edge)-1]+1);
                if(s->edge2) s->edge2=(s->edge2>0?1:-1)*(map[abs(s->edge2)-1]+1);
                if(s->sequential) p->c->seq_count++;
                if(child->signals[i].kind==OUT) {
                    int target=connection[i];
                    int root=addnode(p,REF,map[i],0,0,s->width,0);
                    p->c->signals[target].root=root;
                }
            }
        }
    }
    free(child); return p->bad?-1:0;
}
static int compile_module(vs_circuit *c,const design *d,int index,int level) {
    memset(c,0,sizeof(*c)); c->clock=-1;
    parser p={.c=c,.p=d->start[index],.origin=d->origin,.line=d->line[index],.design=d,.level=level}; next(&p);
    need(&p,"module");
    if(!ident(&p)) fail(&p,"Expected module name"); else next(&p);
    if(take(&p,"(")) {
        int kind=0,w=1,reg=0;
        while(!p.bad && !is(&p,")")) {
            if(is(&p,"input")||is(&p,"output")) {
                kind=is(&p,"input")?IN:OUT; next(&p);
                reg=0;
                if(is(&p,"wire") || is(&p,"reg")) {reg=is(&p,"reg"); next(&p);}
                w=range(&p);
            }
            declare(&p,kind,w,reg);
            if(!take(&p,",")) break;
        }
        need(&p,")");
    }
    need(&p,";");
    while(!p.bad && !is(&p,"endmodule") && p.tok[0]) {
        int kind=0;
        int reg=0;
        if(is(&p,"input")||is(&p,"output")||is(&p,"wire")||is(&p,"reg")) {
            reg=is(&p,"reg"); kind=is(&p,"input")?IN:is(&p,"output")?OUT:WIRE; next(&p);
        }
        if(kind) {
            if(is(&p,"wire") || is(&p,"reg")) {reg=is(&p,"reg"); next(&p);}
            int w=range(&p);
            do {
                int first=c->ns;
                declare(&p,kind,w,reg);
                if(!p.bad && take(&p,"[")) {
                    if(first>=c->ns) {fail(&p,"Invalid memory declaration"); break;}
                    declare_memory(&p,first);
                }
            } while(!p.bad && take(&p,","));
            need(&p,";");
        } else if(take(&p,"assign")) {
            int i=find(&p,p.tok);
            if(i<0 || c->signals[i].kind==IN || c->signals[i].is_reg || !c->signals[i].kind || c->signals[i].root>=0) {
                fail(&p,"Invalid or multiply driven assignment"); break;
            }
            next(&p); need(&p,"="); int root=expr(&p,1,0);
            if(!p.bad) c->signals[i].root=root;
            need(&p,";");
        } else if(take(&p,"always")) {
            p.block_id++;
            need(&p,"@");
            if(take(&p,"*")) {
                p.comb=1;
            } else {
                need(&p,"(");
                if(take(&p,"*")) {
                    need(&p,")"); p.comb=1;
                } else {
                    p.comb=0; p.edge2=0;
                    int *edge=&p.edge;
                    for(int k=0;k<2;k++) {
                        int sign=is(&p,"posedge")?1:is(&p,"negedge")?-1:0;
                        if(!sign) {fail(&p,"Expected posedge or negedge"); break;}
                        next(&p); int clk=find(&p,p.tok);
                        if(clk<0 || c->signals[clk].width!=1) {fail(&p,"Edge signal must be scalar"); break;}
                        *edge=sign*(clk+1);
                        if(c->clock<0 && c->signals[clk].kind==IN) c->clock=clk;
                        next(&p);
                        if(!take(&p,"or") && !take(&p,",")) break;
                        if(k==1) {fail(&p,"At most two edge signals supported"); break;}
                        edge=&p.edge2;
                    }
                    need(&p,")");
                }
            }
            statement(&p,-1,0);
            p.comb=0;
        } else if(gate_kind(p.tok)) {
            if(gate_primitive(&p,gate_kind(p.tok))) break;
        } else if(ident(&p)) {
            if(instance(&p)) break;
        } else fail(&p,"Unsupported statement");
    }
    need(&p,"endmodule");
    for(int i=0;i<c->ns && !p.bad;i++)
        if(!c->signals[i].kind || (c->signals[i].kind!=IN && c->signals[i].root<0)) {
            char msg[64]; snprintf(msg,sizeof(msg),"Undeclared or undriven signal %.31s",c->signals[i].name);
            fail(&p,msg);
        }
    uint32_t in[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    if(!p.bad && vs_eval(c,in,out)) {
        int i=unresolved_signal(c);
        char msg[80];
        if(i>=0) snprintf(msg,sizeof(msg),"Combinational cycle or unresolved dependency at %.31s",c->signals[i].name);
        else snprintf(msg,sizeof(msg),"Expression evaluation exceeded limits");
        fail(&p,msg);
    }
    if(!p.bad && c->seq_count) {
        uint32_t state[VS_MAX_SIGNALS]={0};
        if(vs_step(c,in,state,out)) fail(&p,"Invalid clocked expression");
    }
    return p.bad?-1:0;
}

int vs_compile(vs_circuit *c,const char *source) {
    memset(c,0,sizeof(*c)); c->clock=-1;
    design d={.origin=source};
    parser p={.c=c,.p=source,.origin=source,.line=1}; next(&p);
    while(!p.bad && p.tok[0]) {
        if(d.count==MAX_MODULES) {fail(&p,"Too many modules"); break;}
        if(!is(&p,"module")) {fail(&p,"Expected module definition"); break;}
        // p.p points just past the token. Locate its start without scanning comments.
        d.start[d.count]=p.p-6; d.line[d.count]=p.line;
        next(&p);
        if(!ident(&p)) {fail(&p,"Expected module name"); break;}
        for(int i=0;i<d.count;i++)
            if(!strcmp(d.name[i],p.tok)) {fail(&p,"Duplicate module definition"); break;}
        if(p.bad) break;
        strcpy(d.name[d.count++],p.tok);
        while(!p.bad && p.tok[0] && !is(&p,"endmodule")) next(&p);
        if(!is(&p,"endmodule")) {fail(&p,"Missing endmodule"); break;}
        next(&p);
    }
    if(p.bad || !d.count) {if(!p.bad) fail(&p,"Expected module definition"); return -1;}
    return compile_module(c,&d,0,0);
}
// Propagate the assignment width through arithmetic and bitwise expressions.
static int eval(const vs_circuit *c,int n,const uint32_t *v,int context,int depth,uint32_t *result) {
    if(n<0 || n>=c->nn || depth>64) return -1;
    vs_node t=c->nodes[n]; int w=maxw(t.width,context); uint32_t a=0,b=0;
    if(t.op==REF) {*result=v[t.a]&mask(w); return 0;}
    if(t.op==LIT) {*result=t.value&mask(w); return 0;}
    if(t.op==CAST) {
        if(eval(c,t.a,v,t.width,depth+1,&a)) return -1;
        *result=a&mask(t.width); return 0;
    }
    if(t.op==SLICE) {
        if(eval(c,t.a,v,0,depth+1,&a)) return -1;
        *result=(a>>t.b)&mask(t.width); return 0;
    }
    if(t.op==MUX) {
        if(eval(c,t.a,v,0,depth+1,&a) || eval(c,a?t.b:t.c,v,w,depth+1,&b)) return -1;
        *result=b&mask(w); return 0;
    }
    if(t.op==MEMREAD) {
        if(eval(c,t.a,v,0,depth+1,&a)) return -1;
        *result=a<(uint32_t)t.c?v[t.b+(int)a]&mask(t.width):0; return 0;
    }
    if(t.op==BITSEL) {
        if(eval(c,t.a,v,0,depth+1,&a) || eval(c,t.b,v,0,depth+1,&b)) return -1;
        *result=b>=(uint32_t)c->nodes[t.a].width?0:(a>>b)&1; return 0;
    }
    if(t.op==CONCAT) {
        if(eval(c,t.a,v,0,depth+1,&a) || eval(c,t.b,v,0,depth+1,&b)) return -1;
        int bw=c->nodes[t.b].width;
        *result=bw>=32?b:((a<<bw)|b); return 0;
    }
    if(t.op>=REDAND && t.op<=REDXNOR) {
        if(eval(c,t.a,v,0,depth+1,&a)) return -1;
        int all=a==mask(c->nodes[t.a].width), parity=0;
        for(uint32_t x=a;x;x&=x-1) parity^=1;
        *result=t.op==REDAND?all:t.op==REDOR?!!a:t.op==REDXOR?parity:
                t.op==REDNAND?!all:t.op==REDNOR?!a:!parity;
        return 0;
    }
    if(t.op==LAND || t.op==LOR) {
        if(eval(c,t.a,v,0,depth+1,&a) || eval(c,t.b,v,0,depth+1,&b)) return -1;
        *result=t.op==LAND?(!!a && !!b):(!!a || !!b); return 0;
    }
    if(t.op==LNOT) {
        if(eval(c,t.a,v,0,depth+1,&a)) return -1;
        *result=!a; return 0;
    }
    if(t.op>=EQ && t.op<=GE) {
        int ow=maxw(c->nodes[t.a].width,c->nodes[t.b].width);
        if(eval(c,t.a,v,ow,depth+1,&a) || eval(c,t.b,v,ow,depth+1,&b)) return -1;
        *result=t.op==EQ?a==b:t.op==NE?a!=b:t.op==LT?a<b:t.op==GT?a>b:t.op==LE?a<=b:a>=b;
        return 0;
    }
    if(eval(c,t.a,v,w,depth+1,&a)) return -1;
    if(t.op==INV) {*result=(~a)&mask(w); return 0;}
    if(t.op==NEG) {*result=(0u-a)&mask(w); return 0;}
    if(t.op==SHL || t.op==SHR || t.op==POW) {
        if(eval(c,t.b,v,0,depth+1,&b)) return -1;
        if(t.op==SHL) *result=b>=32?0:(a<<b)&mask(w);
        else if(t.op==SHR) *result=b>=32?0:a>>b;
        else {
            uint32_t r=1;
            while(b) {if(b&1) r*=a; a*=a; b>>=1;}
            *result=r&mask(w);
        }
        return 0;
    }
    if(eval(c,t.b,v,w,depth+1,&b)) return -1;
    uint32_t r;
    switch(t.op) {
    case AND:r=a&b;break; case XOR:r=a^b;break; case XNOR:r=~(a^b);break;
    case OR:r=a|b;break; case ADD:r=a+b;break; case SUB:r=a-b;break;
    case MUL:r=a*b;break; case DIV:r=b?a/b:0;break; case MOD:r=b?a%b:0;break;
    default:return -1;
    }
    *result=r&mask(w); return 0;
}
static int ready(const vs_circuit *c,int n,const uint8_t *done,int depth) {
    if(n<0 || n>=c->nn || depth>64) return 0;
    vs_node t=c->nodes[n];
    if(t.op==REF) return done[t.a];
    if(t.op==LIT) return 1;
    if(t.op==MEMREAD) {
        if(!ready(c,t.a,done,depth+1)) return 0;
        for(int i=0;i<t.c;i++) if(!done[t.b+i]) return 0;
        return 1;
    }
    if(!ready(c,t.a,done,depth+1)) return 0;
    if(unary_op(t.op)) return 1;
    if(!ready(c,t.b,done,depth+1)) return 0;
    return t.op!=MUX || ready(c,t.c,done,depth+1);
}
static int unresolved_signal(const vs_circuit *c) {
    uint8_t done[VS_MAX_SIGNALS]={0};
    for(int i=0;i<c->ns;i++) done[i]=c->signals[i].kind==IN || c->signals[i].sequential;
    for(int pass=0;pass<c->ns;pass++) {
        int progress=0;
        for(int i=0;i<c->ns;i++) if(!done[i] && ready(c,c->signals[i].root,done,0)) {
            done[i]=1; progress=1;
        }
        if(!progress) break;
    }
    for(int i=0;i<c->ns;i++) if(!done[i]) return i;
    return -1;
}
int vs_eval_state(const vs_circuit *c,const uint32_t *inputs,const uint32_t *state,uint32_t *values) {
    uint8_t done[VS_MAX_SIGNALS]={0};
    for(int i=0;i<c->ns;i++) {
        if(c->signals[i].kind==IN) {
            done[i]=1; values[i]=inputs[i]&mask(c->signals[i].width);
        } else if(c->signals[i].sequential) {
            done[i]=1; values[i]=(state?state[i]:0)&mask(c->signals[i].width);
        }
    }
    for(int pass=0;pass<c->ns;pass++) {
        int pending=0, progress=0;
        for(int i=0;i<c->ns;i++) if(!done[i]) {
            int root=c->signals[i].root; uint32_t value;
            if(ready(c,root,done,0) && !eval(c,root,values,c->signals[i].width,0,&value)) {
                values[i]=value&mask(c->signals[i].width); done[i]=1; progress++;
            } else pending++;
        }
        if(!pending) return 0;
        if(!progress) return -1;
    }
    return -1;
}
int vs_eval(const vs_circuit *c,const uint32_t *inputs,uint32_t *values) {
    return vs_eval_state(c,inputs,NULL,values);
}
static int edge_fired(int edge,const uint32_t *old,const uint32_t *now) {
    if(!edge) return 0;
    int i=abs(edge)-1;
    return edge>0?(!old[i] && now[i]):(old[i] && !now[i]);
}
int vs_event(const vs_circuit *c,const uint32_t *inputs,const uint32_t *previous,
             uint32_t *state,uint32_t *values) {
    uint32_t old[VS_MAX_SIGNALS], next_state[VS_MAX_SIGNALS];
    uint8_t update[VS_MAX_SIGNALS];
    memcpy(old,previous,c->ns*sizeof(*old));
    for(int delta=0;delta<32;delta++) {
        if(vs_eval_state(c,inputs,state,values)) return -1;
        int fired=0;
        memset(update,0,sizeof(update));
        for(int i=0;i<c->ns;i++) if(c->signals[i].sequential &&
            (edge_fired(c->signals[i].edge,old,values) || edge_fired(c->signals[i].edge2,old,values))) {
            uint32_t value;
            if(eval(c,c->signals[i].root,values,c->signals[i].width,0,&value)) return -1;
            next_state[i]=value&mask(c->signals[i].width); update[i]=1; fired=1;
        }
        if(!fired) return 0;
        memcpy(old,values,c->ns*sizeof(*old));
        for(int i=0;i<c->ns;i++) if(update[i]) state[i]=next_state[i];
    }
    return -1;
}
int vs_step(const vs_circuit *c,const uint32_t *inputs,uint32_t *state,uint32_t *values) {
    if(vs_eval_state(c,inputs,state,values)) return -1;
    uint32_t next_state[VS_MAX_SIGNALS];
    for(int i=0;i<c->ns;i++) if(c->signals[i].sequential) {
        uint32_t v;
        if(eval(c,c->signals[i].root,values,c->signals[i].width,0,&v)) return -1;
        next_state[i]=v&mask(c->signals[i].width);
    }
    for(int i=0;i<c->ns;i++) if(c->signals[i].sequential) state[i]=next_state[i];
    return vs_eval_state(c,inputs,state,values);
}

size_t vs_design_end(const char *source) {
    vs_circuit *scratch=calloc(1,sizeof(*scratch));
    if(!scratch) return strlen(source);
    parser p={.c=scratch,.p=source,.line=1}; next(&p);
    size_t end=strlen(source); int first=1;
    while(!p.bad && p.tok[0]) {
        if(!is(&p,"module")) break;
        const char *start=p.p-6;
        next(&p);
        while(!p.bad && p.tok[0] && !is(&p,"endmodule")) {
            if(!first && is(&p,"initial")) {end=(size_t)(start-source); goto done;}
            next(&p);
        }
        if(!take(&p,"endmodule")) break;
        first=0;
    }
done:
    free(scratch); return end;
}

size_t vs_module_end(const char *source,char name[VS_NAME]) {
    vs_circuit *scratch=calloc(1,sizeof(*scratch));
    if(!scratch) return 0;
    parser p={.c=scratch,.p=source,.line=1}; next(&p);
    size_t end=0;
    if(take(&p,"module") && ident(&p)) {
        strcpy(name,p.tok);
        while(!p.bad && p.tok[0] && !is(&p,"endmodule")) next(&p);
        if(!p.bad && is(&p,"endmodule")) end=(size_t)(p.p-source);
    }
    free(scratch); return end;
}

typedef struct {
    parser p;
    uint32_t inputs[VS_MAX_SIGNALS], state[VS_MAX_SIGNALS], values[VS_MAX_SIGNALS], previous[VS_MAX_SIGNALS];
    vs_tb_result *r;
    vs_trace_fn trace;
    void *arg;
    int finished;
} tb_context;
static int tb_eval(tb_context *t) {
    if(vs_eval_state(t->p.c,t->inputs,t->state,t->values)) {
        fail(&t->p,"Testbench evaluation failed"); return -1;
    }
    return 0;
}
static void tb_trace(tb_context *t) {
    if(!tb_eval(t) && t->trace) t->trace(t->arg,t->r->time,t->values);
}
static void tb_settle(tb_context *t) {
    if(vs_event(t->p.c,t->inputs,t->previous,t->state,t->values)) {
        fail(&t->p,"Event settling exceeded limit"); return;
    }
    memcpy(t->previous,t->values,t->p.c->ns*sizeof(uint32_t));
    if(t->trace) t->trace(t->arg,t->r->time,t->values);
}
static int tb_expr(tb_context *t,int context,uint32_t *value) {
    parser *p=&t->p; int saved=p->c->nn;
    if(tb_eval(t)) return -1;
    int n=expr(p,1,0);
    int rc=p->bad?-1:eval(p->c,n,t->values,context,0,value);
    p->c->nn=saved;
    if(rc && !p->bad) fail(p,"Invalid testbench expression");
    return rc;
}
static void tb_statement(tb_context *t,int active,int depth) {
    parser *p=&t->p;
    if(p->bad) return;
    active=active && !t->finished;
    if(depth>16 || ++t->r->events>10000) {fail(p,"Testbench limit exceeded"); return;}
    if(take(p,";")) return;
    if(take(p,"begin")) {
        while(!p->bad && p->tok[0] && !is(p,"end")) tb_statement(t,active,depth+1);
        need(p,"end");
        return;
    }
    if(take(p,"#")) {
        int delay=decimal(p);
        if(delay<0 || t->r->time+(uint64_t)delay>UINT64_C(1000000000)) {fail(p,"Time limit exceeded"); return;}
        if(active) {
            tb_settle(t);
            t->r->time+=(uint64_t)delay;
        }
        if(take(p,";")) return;
        tb_statement(t,active,depth+1); return;
    }
    if(take(p,"if")) {
        need(p,"("); uint32_t cond=0; tb_expr(t,0,&cond); need(p,")");
        if(active) t->r->checks++;
        tb_statement(t,active && cond!=0,depth+1);
        if(take(p,"else")) tb_statement(t,active && cond==0,depth+1);
        return;
    }
    if(take(p,"$")) {
        int error=is(p,"error")||is(p,"fatal"), finish=is(p,"finish"), display=is(p,"display");
        if(!error && !finish && !display) {fail(p,"Unsupported system task"); return;}
        next(p);
        if(take(p,"(")) {
            if(active && display && p->tok[0]=='"') {
                char msg[VS_NAME]; strcpy(msg,p->tok);
                size_t len=strlen(msg);
                if(len>1 && msg[len-1]=='"') msg[len-1]=0;
                printf("TB @%llu: %s\n",(unsigned long long)t->r->time,msg+1);
            }
            int nesting=1;
            while(!p->bad && p->tok[0] && nesting) {
                if(is(p,"(")) nesting++;
                else if(is(p,")")) nesting--;
                next(p);
            }
            if(nesting) {fail(p,"Unclosed system task"); return;}
        }
        need(p,";");
        if(active && error) t->r->failures++;
        if(active && finish) t->finished=1;
        return;
    }
    int i=find(p,p->tok);
    if(i<0 || p->c->signals[i].kind!=IN) {fail(p,"Testbench may assign DUT inputs only"); return;}
    next(p); need(p,"="); uint32_t value=0;
    tb_expr(t,p->c->signals[i].width,&value); need(p,";");
    if(p->bad || !active) return;
    t->inputs[i]=value&mask(p->c->signals[i].width);
}
int vs_testbench(vs_circuit *c,const char *source,const char *dut_name,
                 vs_tb_result *result,vs_trace_fn trace,void *arg) {
    memset(result,0,sizeof(*result));
    tb_context t={.p={.c=c,.p=source,.line=1},.r=result,.trace=trace,.arg=arg};
    parser *p=&t.p; next(p); need(p,"module");
    if(!ident(p)) fail(p,"Expected testbench name"); else next(p);
    if(take(p,"(")) need(p,")");
    need(p,";");
    int instantiated=0, initial=0;
    while(!p->bad && p->tok[0] && !is(p,"endmodule")) {
        if(is(p,"reg") || is(p,"wire")) {
            next(p); int w=range(p);
            do {
                int i=find(p,p->tok);
                if(i<0 || c->signals[i].width!=w) {fail(p,"Testbench declaration must match DUT signal"); break;}
                next(p);
            } while(!p->bad && take(p,","));
            need(p,";");
        } else if(take(p,"initial")) {
            if(!instantiated) {fail(p,"Place DUT instance before initial block"); break;}
            if(initial++) {fail(p,"Only one initial block supported"); break;}
            tb_trace(&t);
            tb_statement(&t,1,0);
            // Statements after $finish are parsed without executing them.
        } else if(is(p,dut_name)) {
            next(p);
            if(instantiated++ || !ident(p)) {fail(p,"Expected one DUT instance"); break;}
            next(p); need(p,"(");
            if(!is(p,")")) do {
                need(p,"."); int i=find(p,p->tok);
                if(i<0) {fail(p,"Unknown DUT port"); break;}
                char name[VS_NAME]; strcpy(name,p->tok); next(p); need(p,"(");
                if(!is(p,name)) {fail(p,"Use matching port and signal names"); break;}
                next(p); need(p,")");
            } while(!p->bad && take(p,","));
            need(p,")"); need(p,";");
        } else {fail(p,"Unsupported testbench statement"); break;}
    }
    need(p,"endmodule");
    if(!p->bad && (!instantiated || !initial)) fail(p,"Testbench needs one DUT and one initial block");
    if(!p->bad) tb_settle(&t);
    return p->bad?-1:0;
}
int vs_has_code(const char *s) {
    for(;;) {
        while(isspace((unsigned char)*s)) s++;
        if(s[0]=='/' && s[1]=='/') {while(*s && *s!='\n') s++; continue;}
        if(s[0]=='/' && s[1]=='*') {
            s+=2;
            while(*s && !(s[0]=='*' && s[1]=='/')) s++;
            if(!*s) return 1;
            s+=2; continue;
        }
        return *s!=0;
    }
}
