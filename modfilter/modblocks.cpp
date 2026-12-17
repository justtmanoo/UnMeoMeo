#include <cstdlib>
#include "modfilter.hpp"
#include "machdetect.hpp"
#include "modfilterinternal.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../opcodemap/instrdecode.hpp"
#include "../evalmini/strops.hpp"
#include "../rendereng/blockgen.hpp"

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
    auto closeRun = [&]() {
        if (run.empty()) return;
        size_t lastSeed = 0;
        bool any = false;
        for (size_t q = 0; q < run.size(); q++) {
            if (seeds.count(run[q])) {
                lastSeed = q + 1;
                any = true;
            }
        }
        if (any) for (size_t q = 0; q < lastSeed; q++) machinery.insert(run[q]);
        run.clear();
    };
    for (auto& ev : events) {
        if (ev.second == "import" || ev.second == "loop") closeRun();
        else run.push_back(ev.first);
    }
    closeRun();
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
        if (hit) { continue; }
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
        if (hasCjkCode(txt)) { continue; }
        if (txt.find("??") != std::string::npos) { continue; }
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
                std::vector<NodePtr> tn;
                walkNodes(f->test, tn);
                bool named = false;
                for (auto& x : tn) {
                    if (!x || x->kind != NName) continue;
                    if (x->name != "True" && x->name != "False" && x->name != "None") named = true;
                }
                if (!named) continue;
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
    out = fixOrphanHeaders(out);
    out = deadImportSweep(out, kept);
    out = fixOrphanHeaders(out);
    return out;
}

}
