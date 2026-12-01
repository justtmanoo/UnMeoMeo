#include "modfilter.hpp"
#include "machdetect.hpp"
#include "modfilterinternal.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../opcodemap/instrdecode.hpp"
#include "../evalmini/strops.hpp"
#include "../rendereng/blockgen.hpp"
#include <sstream>

namespace unmeo {

bool parseBlockTree(const std::string& txt, NodePtr& root) {
    ParseResult r = parsePythonModule(txt);
    if (!r.ok) return false;
    root = r.root;
    return true;
}

namespace {

struct BlockGroup {
    std::vector<std::vector<std::string>> blocks;
};

BlockGroup groupBlocks(const std::vector<std::string>& lines) {
    BlockGroup g;
    for (auto& ln : lines) {
        std::string s2 = trimCopy(ln);
        bool clause = startsWith(s2, "else:") || startsWith(s2, "elif ") || startsWith(s2, "except") || startsWith(s2, "finally:");
        if (clause && !g.blocks.empty() && !trimCopy(g.blocks.back().back()).empty()) {
            g.blocks.back().push_back(ln);
        } else if (!s2.empty() && (ln.empty() || !isspace((unsigned char)ln[0]))) {
            g.blocks.push_back({ln});
        } else if (!g.blocks.empty()) {
            g.blocks.back().push_back(ln);
        } else if (!s2.empty()) {
            g.blocks.push_back({ln});
        }
    }
    return g;
}

std::set<std::string> holderNames(const std::shared_ptr<PyCode>& module) {
    std::set<std::string> h;
    for (auto& k : module->consts) {
        if (k.isCode() && isDecodeHolderDef(k.code)) h.insert(k.code->name);
    }
    return h;
}

std::set<std::string> dunderNames(const std::shared_ptr<PyCode>& module) {
    std::set<std::string> h;
    for (auto& k : module->consts) {
        if (k.isCode() && startsWith(k.code->name, "__")) h.insert(k.code->name);
    }
    return h;
}

std::set<std::string> machineryRun(const std::shared_ptr<PyCode>& module, const std::set<std::string>& holders) {
    std::set<std::string> seeds = findMachinerySeeds(module);
    std::set<std::string> machinery;
    if (seeds.empty()) return machinery;
    std::vector<Ins> mins = decodeInsns(module, module->minor);
    std::vector<std::pair<std::string, std::string>> events;
    for (size_t k = 0; k < mins.size(); k++) {
        const Ins& x = mins[k];
        if (x.op != "STORE_NAME" && x.op != "STORE_GLOBAL") continue;
        std::string nm = x.nameval;
        if (nm.empty()) continue;
        if (isCjkName(nm) || startsWith(nm, "__") || holders.count(nm) || nm == "_") continue;
        std::string kind = "assign";
        for (size_t b = k; b-- > 0 && b >= (k >= 10 ? k - 10 : 0);) {
            const std::string& po = mins[b].op;
            if (po == "IMPORT_NAME") {
                kind = "import";
                break;
            }
            if (po == "MAKE_FUNCTION" || po == "LOAD_BUILD_CLASS") {
                kind = "def";
                break;
            }
            if (po == "GET_ITER") {
                kind = "loop";
                break;
            }
        }
        events.push_back({nm, kind});
    }
    std::vector<std::string> run;
    for (auto& ev : events) {
        if (ev.second == "import") {
            if (!run.empty()) {
                for (auto& r : run) if (seeds.count(r)) {
                    for (auto& q : run) machinery.insert(q);
                    break;
                }
                run.clear();
            }
        } else if (ev.second == "loop") {
            continue;
        } else {
            run.push_back(ev.first);
        }
    }
    if (!run.empty()) {
        for (auto& r : run) if (seeds.count(r)) {
            for (auto& q : run) machinery.insert(q);
            break;
        }
    }
    return machinery;
}

bool allPass(const std::vector<NodePtr>& stmts) {
    for (auto& x : stmts) if (!x || x->kind != NPass) return false;
    return true;
}

bool branchesPass(const std::vector<NodePtr>& orelse) {
    for (auto& o : orelse) {
        if (!o) continue;
        if (o->kind == NIf) {
            if (!allPass(o->body) || !branchesPass(o->orelse)) return false;
        } else if (o->kind != NPass) return false;
    }
    return true;
}

std::vector<std::string> fixOrphanHeaders(const std::vector<std::string>& lines) {
    std::vector<std::string> fixed;
    for (auto& ln : lines) {
        if (!trimCopy(ln).empty()) {
            int curInd = indentWidth(ln);
            int j = (int)fixed.size() - 1;
            while (j >= 0 && trimCopy(fixed[(size_t)j]).empty()) j--;
            if (j >= 0 && trimCopy(fixed[(size_t)j]).size() && fixed[(size_t)j].size() && trimCopy(fixed[(size_t)j]).back() == ':'
                    && indentWidth(fixed[(size_t)j]) >= curInd) {
                fixed.insert(fixed.begin() + j + 1, std::string((size_t)(indentWidth(fixed[(size_t)j]) + 4), ' ') + "pass");
            }
        }
        fixed.push_back(ln);
    }
    if (!fixed.empty() && !trimCopy(fixed.back()).empty() && trimCopy(fixed.back()).back() == ':') {
        fixed.push_back(std::string((size_t)(indentWidth(fixed.back()) + 4), ' ') + "pass");
    }
    return fixed;
}

std::string replaceText(std::string s, const std::string& from, const std::string& to) {
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}

std::vector<std::string> deadImportSweep(const std::vector<std::string>& out, const std::vector<std::vector<std::string>>& kept) {
    NodePtr tree;
    if (!parseBlockTree(joinLines(out, "\n"), tree)) return out;
    if (tree->body.size() != kept.size()) return out;
    std::vector<std::set<std::string>> d2, l2;
    for (auto& node : tree->body) {
        std::set<std::string> d, l;
        std::vector<NodePtr> all;
        walkNodes(node, all);
        for (auto& nd : all) {
            if (nd->kind == NName) {
                if (nd->isStore) d.insert(nd->name);
                else l.insert(nd->name);
            } else if (nd->kind == NAlias) {
                std::string nm = nd->asname;
                if (nm.empty()) {
                    nm = nd->name;
                    size_t dd = nm.find('.');
                    if (dd != std::string::npos) nm = nm.substr(0, dd);
                }
                d.insert(nm);
            }
        }
        d2.push_back(d);
        l2.push_back(l);
    }
    std::vector<std::string> out2;
    for (size_t k = 0; k < tree->body.size(); k++) {
        NodePtr node = tree->body[k];
        if (node->kind == NImport || node->kind == NImportFrom) {
            std::set<std::string> later;
            for (size_t m = 0; m < tree->body.size(); m++) {
                if (m != k) for (auto& x : l2[m]) later.insert(x);
            }
            bool any = false;
            for (auto& b : d2[k]) if (later.count(b)) {
                any = true;
                break;
            }
            if (!any) continue;
        }
        for (auto& l : kept[k]) out2.push_back(l);
    }
    return out2;
}

}

std::vector<std::string> filterModuleLines(const std::vector<std::string>& lines, const std::shared_ptr<PyCode>& module) {
    std::set<std::string> holders = holderNames(module);
    std::set<std::string> dunders = dunderNames(module);
    BlockGroup g = groupBlocks(lines);
    std::set<std::string> selfread;
    selfread.insert("j");
    std::set<std::string> machinery = machineryRun(module, holders);
    std::string wc = wordClass();
    std::vector<std::vector<std::string>> kept;
    for (auto& blk : g.blocks) {
        std::string s = trimCopy(blk[0]);
        std::string txt = joinLines(blk, "\n");
        if (startsWith(s, "return ")) continue;
        bool openFile = txt.find("open(__file__") != std::string::npos
                || regexSearch("open\\(globals\\(\\)\\[\\s*['\"]__file__['\"]\\s*\\]", txt);
        std::string m1;
        bool hasM = regexGroup1Search("(" + wc + "+)\\s*=", s, m1);
        if (openFile) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        std::string first = regexGroup1("(" + wc + "+)", s);
        if (startsWith(first, "__") || holders.count(first)) continue;
        if (hasM && (startsWith(m1, "__") || holders.count(m1))) continue;
        std::string md;
        bool hasMd = regexGroup1Search("(?:def|class)\\s+(" + wc + "+)", s, md);
        std::string machName = hasMd ? md : (hasM ? m1 : "");
        if ((hasMd || hasM) && machinery.count(machName)) continue;
        if (regexFull("(int|len|str|eval|type|id|hash|ord|chr|float|bool|tuple|list|dict|set|repr|round|abs|min|max|sum)\\([^()]*\\)", s)) continue;
        bool hitHolder = false;
        for (auto& h : holders) if (regexSearch("\\b" + h + "\\s*\\(", txt)) {
            hitHolder = true;
            break;
        }
        if (hitHolder) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        bool hitDunder = false;
        for (auto& h : dunders) if (regexSearch("\\b" + h + "\\s*\\(", txt)) {
            hitDunder = true;
            break;
        }
        if (hitDunder) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        std::set<std::string> tnames;
        selfReadNames(txt, tnames);
        bool hit = false;
        for (auto& v : selfread) {
            if (tnames.count(v)) {
                if (hasM && m1 != v) selfread.insert(m1);
                hit = true;
                break;
            }
        }
        if (hit) continue;
        if (regexMatch(wc + "+\\s*=\\s*eval\\(", s)) continue;
        if (regexSearch("\\[globals\\(\\)\\]\\s*=", txt)) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        if (txt.find("_pymeomeo_version") != std::string::npos) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        if (regexSearch("globals\\(\\)\\[", txt) && regexSearch("\\*\\s*(\\d{7,})", txt)) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        if (regexSearch("globals\\(\\)\\[(['\"])[^'\"]*[^\\x00-\\x7f][^'\"]*\\1\\]\\s*=", txt)) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        if (regexMatch("exec\\(\\s*b['\"]", txt)) {
            if (hasM) selfread.insert(m1);
            continue;
        }
        if (hasCjkText(txt)) continue;
        if (txt.find("??") != std::string::npos) continue;
        std::vector<std::string> blk2;
        for (auto& ln : blk) blk2.push_back(replaceText(ln, std::string("??"), std::string("_NeU_")));
        for (auto& ln : blk2) {
            std::string t = trimCopy(ln);
            if (startsWith(t, "_NeU_ ")) {
                int w = (int)(ln.size() - trimCopy(ln).size());
                int real = indentWidth(ln);
                (void)w;
                ln = std::string((size_t)real, ' ') + "pass";
            }
        }
        NodePtr bt;
        bool parsed = parseBlockTree(joinLines(blk2, "\n"), bt);
        if (parsed && bt->body.size() == 1 && bt->body[0]->kind == NIf) {
            NodePtr f = bt->body[0];
            if (allPass(f->body) && branchesPass(f->orelse)) {
                std::string ct = nodeDumpText(f->test) + " " + s;
                if (regexSearch("str\\(|__import__|_author|_phtuankiet|_obf|id='_'\\)|\\b_ \\b|_NeU_|\\bj\\b", ct)) continue;
            }
        }
        if (parsed && bt->body.size() == 1 && bt->body[0]->kind == NFor) {
            NodePtr fo = bt->body[0];
            if (allPass(fo->body) && fo->orelse.empty()) continue;
        }
        if (parsed && bt->body.size() == 1 && bt->body[0]->kind == NTry) {
            NodePtr ty = bt->body[0];
            bool handlersPass = true;
            for (auto& hd : ty->handlers) if (!allPass(hd->body)) handlersPass = false;
            if (allPass(ty->body) && ty->orelse.empty() && ty->finalbody.empty() && handlersPass) continue;
        }
        kept.push_back(blk2);
    }
    std::vector<std::string> out;
    for (auto& blk : kept) for (auto& l : blk) out.push_back(l);
    NodePtr tree;
    bool treeOk = parseBlockTree(joinLines(out, "\n"), tree);
    if (!treeOk) return out;
    if (tree->body.size() != kept.size()) return out;
    std::vector<NodePtr>& nodes = tree->body;
    std::vector<std::set<std::string>> defs, loads, fnloads;
    for (auto& node : nodes) {
        ScopeAnalysis a = analyzeTopNode(node);
        defs.push_back(a.defs);
        loads.push_back(a.loads);
        fnloads.push_back(a.fnloads);
    }
    std::vector<int> seed;
    for (size_t k = 0; k < nodes.size(); k++) {
        NodePtr node = nodes[k];
        bool is = false;
        if (node->kind == NImportFrom && startsWith(node->module, "requests.")) is = true;
        if (node->kind == NImport) {
            for (auto& a : node->names) if (startsWith(a->name, "requests.")) is = true;
        }
        if (node->kind == NClassDef) is = true;
        if (is) seed.push_back((int)k);
    }
    if (!seed.empty()) {
        std::set<int> closure(seed.begin(), seed.end());
        std::set<std::string> allLoads, allDefs;
        for (size_t k = 0; k < nodes.size(); k++) {
            for (auto& x : loads[k]) allLoads.insert(x);
            for (auto& x : fnloads[k]) allLoads.insert(x);
            for (auto& x : defs[k]) allDefs.insert(x);
        }
        std::set<std::string> bnames = builtinsNames();
        std::set<std::string> wild;
        for (auto& x : allLoads) if (!allDefs.count(x) && !bnames.count(x)) wild.insert(x);
        bool changed = true;
        while (changed) {
            changed = false;
            std::set<std::string> cdefs;
            for (int x : closure) for (auto& d : defs[(size_t)x]) cdefs.insert(d);
            for (size_t k = 0; k < nodes.size(); k++) {
                if (closure.count((int)k)) continue;
                std::set<std::string> ld;
                for (auto& x : loads[k]) ld.insert(x);
                for (auto& x : fnloads[k]) ld.insert(x);
                if (ld.empty()) continue;
                bool subset = true, inter = false;
                for (auto& x : ld) {
                    if (!bnames.count(x) && !cdefs.count(x) && !wild.count(x)) subset = false;
                    if (cdefs.count(x)) inter = true;
                }
                if (subset && inter) {
                    closure.insert((int)k);
                    changed = true;
                    break;
                }
            }
        }
        std::set<int> dead;
        bool changed3 = true;
        while (changed3) {
            changed3 = false;
            std::set<int> gone = closure;
            for (int x : dead) gone.insert(x);
            for (size_t k = 0; k < nodes.size(); k++) {
                if (gone.count((int)k)) continue;
                NodePtr node = nodes[k];
                if (node->kind == NAssign) {
                    std::set<std::string> mydefs;
                    for (auto& d : defs[k]) if (d != "_") mydefs.insert(d);
                    if (mydefs.empty()) continue;
                    bool live = false;
                    for (size_t m = 0; m < nodes.size(); m++) {
                        if (m == k || gone.count((int)m)) continue;
                        for (auto& d : mydefs) if (loads[m].count(d) || fnloads[m].count(d)) {
                            live = true;
                            break;
                        }
                        if (live) break;
                    }
                    if (!live) {
                        dead.insert((int)k);
                        changed3 = true;
                    }
                    continue;
                }
                if (node->kind == NFunctionDef || node->kind == NAsyncFunctionDef) {
                    std::string myname = node->name;
                    bool referenced = false;
                    for (size_t m2 = 0; m2 < nodes.size(); m2++) {
                        if (m2 == k) continue;
                        if (loads[m2].count(myname) || fnloads[m2].count(myname)) referenced = true;
                    }
                    if (referenced) continue;
                    bool wildHit = false;
                    for (auto& x : loads[k]) if (wild.count(x)) wildHit = true;
                    for (auto& x : fnloads[k]) if (wild.count(x)) wildHit = true;
                    if (!wildHit) continue;
                    dead.insert((int)k);
                    changed3 = true;
                }
            }
        }
        std::set<std::string> outside;
        for (size_t k = 0; k < nodes.size(); k++) {
            if (closure.count((int)k) || dead.count((int)k)) continue;
            for (auto& x : loads[k]) outside.insert(x);
            for (auto& x : fnloads[k]) outside.insert(x);
        }
        std::set<std::string> cdefs;
        for (int x : closure) for (auto& d : defs[(size_t)x]) cdefs.insert(d);
        bool collide = false;
        for (auto& x : cdefs) if (outside.count(x)) collide = true;
        if (!collide) {
            std::vector<std::vector<std::string>> kept2;
            for (size_t k = 0; k < kept.size(); k++) if (!closure.count((int)k) && !dead.count((int)k)) kept2.push_back(kept[k]);
            kept = kept2;
            out.clear();
            for (auto& blk : kept) for (auto& l : blk) out.push_back(l);
        }
    }
    out = fixOrphanHeaders(out);
    out = deadImportSweep(out, kept);
    out = fixOrphanHeaders(out);
    return out;
}

}
