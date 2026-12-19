#include "vsim.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

enum { IN=1, OUT, WIRE };
enum { REF=1, LIT, INV, LNOT, AND, XOR, OR, ADD, SUB, EQ, NE, LT, GT, LE, GE, MUX, SLICE, CAST };
typedef struct { vs_circuit *c; const char *p; char tok[VS_NAME]; int line, bad, block_id, comb; } parser;
static uint32_t mask(int w) { return w>=32?UINT32_MAX:((UINT32_C(1)<<w)-1); }
static void fail(parser *p,const char *msg) {
    if(!p->bad) snprintf(p->c->error,sizeof(p->c->error),"Line %d: %s (near '%s')",p->line,msg,p->tok);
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
        if((s[0]=='='||s[0]=='!'||s[0]=='<'||s[0]=='>') && s[1]=='=') s+=2;
        else s++;
    }
    size_t n=(size_t)(s-start);
    if(n>=sizeof(p->tok)) {n=sizeof(p->tok)-1; memcpy(p->tok,start,n); p->tok[n]=0; fail(p,"Token too long");}
    else {memcpy(p->tok,start,n); p->tok[n]=0;}
    p->p=s;
}
static int is(parser *p,const char *s) {return !strcmp(p->tok,s);}
static int take(parser *p,const char *s) {if(!is(p,s)) return 0; next(p); return 1;}
static void need(parser *p,const char *s) {if(!take(p,s)) fail(p,s);}
static int ident(parser *p) {return isalpha((unsigned char)p->tok[0])||p->tok[0]=='_';}
static int find(parser *p,const char *s) {
    for(int i=0;i<p->c->ns;i++) if(!strcmp(p->c->signals[i].name,s)) return i;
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
    if(is(p,"~")||is(p,"!")) {
        int op=is(p,"~")?INV:LNOT; next(p);
        int a=atom(p,depth+1); return addnode(p,op,a,0,0,op==LNOT?1:width(p,a),0);
    }
    if(take(p,"(")) {int a=expr(p,1,depth+1); need(p,")"); return a;}
    if(isdigit((unsigned char)p->tok[0])) return literal(p);
    if(ident(p)) {
        int i=find(p,p->tok);
        if(i<0 || !p->c->signals[i].kind) {fail(p,"Unknown signal"); return -1;}
        int w=p->c->signals[i].width; next(p);
        int n=(p->comb && p->c->signals[i].driver==p->block_id &&
               p->c->signals[i].root>=0) ?
               addnode(p,CAST,p->c->signals[i].root,0,0,w,0) :
               addnode(p,REF,i,0,0,w,0);
        if(take(p,"[")) {
            int hi=decimal(p), lo=hi;
            if(take(p,":")) lo=decimal(p);
            need(p,"]");
            if(lo<0 || hi<lo || hi>=w) {fail(p,"Invalid bit select"); return -1;}
            n=addnode(p,SLICE,n,lo,0,hi-lo+1,0);
        }
        return n;
    }
    fail(p,"Expected expression"); return -1;
}
static int operator(parser *p,int *op) {
    const char *names[]={"|","^","&","==","!=","<",">","<=",">=","+","-"};
    int ops[]={OR,XOR,AND,EQ,NE,LT,GT,LE,GE,ADD,SUB};
    int prec[]={2,3,4,5,5,6,6,6,6,7,7};
    for(int i=0;i<11;i++) if(is(p,names[i])) {*op=ops[i]; return prec[i];}
    return 0;
}
static int expr(parser *p,int min,int depth) {
    if(depth>32) {fail(p,"Expression nested too deeply"); return -1;}
    int a=atom(p,depth);
    while(!p->bad) {
        int op=0, pr=operator(p,&op);
        if(pr<min) break;
        next(p); int b=expr(p,pr+1,depth+1);
        int w=(op>=EQ && op<=GE)?1:maxw(width(p,a),width(p,b));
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
}
int vs_compile(vs_circuit *c,const char *source) {
    memset(c,0,sizeof(*c)); c->clock=-1; parser p={.c=c,.p=source,.line=1}; next(&p);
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
            do {declare(&p,kind,w,reg);} while(!p.bad && take(&p,","));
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
                    p.comb=0; need(&p,"posedge");
                    int clk=find(&p,p.tok);
                    if(clk<0 || c->signals[clk].kind!=IN || c->signals[clk].width!=1) {
                        fail(&p,"Clock must be a scalar input"); break;
                    }
                    if(c->clock>=0 && c->clock!=clk) {fail(&p,"Only one clock supported"); break;}
                    c->clock=clk; next(&p); need(&p,")");
                }
            }
            statement(&p,-1,0);
            p.comb=0;
        } else fail(&p,"Unsupported statement");
    }
    need(&p,"endmodule");
    if(p.tok[0]) fail(&p,"Only one module is supported");
    for(int i=0;i<c->ns && !p.bad;i++)
        if(!c->signals[i].kind || (c->signals[i].kind!=IN && c->signals[i].root<0)) fail(&p,"Undeclared or undriven signal");
    uint32_t in[VS_MAX_SIGNALS]={0}, out[VS_MAX_SIGNALS];
    if(!p.bad && vs_eval(c,in,out)) fail(&p,"Cycle or expression too complex");
    if(!p.bad && c->seq_count) {
        uint32_t state[VS_MAX_SIGNALS]={0};
        if(vs_step(c,in,state,out)) fail(&p,"Invalid clocked expression");
    }
    return p.bad?-1:0;
}
// Propagate the assignment width through arithmetic and bitwise expressions.
static int eval(const vs_circuit *c,int n,const uint32_t *v,int context,int depth,uint32_t *result) {
    if(n<0 || n>=c->nn || depth>64) return -1;
    vs_node t=c->nodes[n]; int w=maxw(t.width,context); uint32_t a=0,b=0,d=0;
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
        if(eval(c,t.a,v,0,depth+1,&a) || eval(c,t.b,v,w,depth+1,&b) || eval(c,t.c,v,w,depth+1,&d)) return -1;
        *result=(a?b:d)&mask(w); return 0;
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
    if(eval(c,t.b,v,w,depth+1,&b)) return -1;
    uint32_t r=t.op==AND?(a&b):t.op==XOR?(a^b):t.op==OR?(a|b):t.op==ADD?(a+b):(a-b);
    *result=r&mask(w); return 0;
}
static int ready(const vs_circuit *c,int n,const uint8_t *done,int depth) {
    if(n<0 || n>=c->nn || depth>64) return 0;
    vs_node t=c->nodes[n];
    if(t.op==REF) return done[t.a];
    if(t.op==LIT) return 1;
    if(!ready(c,t.a,done,depth+1)) return 0;
    if(t.op==INV || t.op==LNOT || t.op==SLICE || t.op==CAST) return 1;
    if(!ready(c,t.b,done,depth+1)) return 0;
    return t.op!=MUX || ready(c,t.c,done,depth+1);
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

size_t vs_module_end(const char *source,char name[VS_NAME]) {
    vs_circuit scratch={0};
    parser p={.c=&scratch,.p=source,.line=1}; next(&p);
    if(!take(&p,"module") || !ident(&p)) return 0;
    strcpy(name,p.tok);
    while(!p.bad && p.tok[0] && !is(&p,"endmodule")) next(&p);
    return p.bad || !is(&p,"endmodule") ? 0 : (size_t)(p.p-source);
}

typedef struct {
    parser p;
    uint32_t inputs[VS_MAX_SIGNALS], state[VS_MAX_SIGNALS], values[VS_MAX_SIGNALS];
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
static int tb_expr(tb_context *t,int context,uint32_t *value) {
    parser *p=&t->p; int saved=p->c->nn;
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
        if(active) {t->r->time+=(uint64_t)delay; tb_trace(t);}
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
    uint32_t old=t->inputs[i];
    t->inputs[i]=value&mask(p->c->signals[i].width);
    if(p->c->seq_count && i==p->c->clock && !old && t->inputs[i]) {
        if(vs_step(p->c,t->inputs,t->state,t->values)) {fail(p,"Clock step failed"); return;}
    }
    tb_trace(t);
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
