#include <tuple>
#include <algorithm>
#include "PatternStore.hh"
#include "Exceptions.hh"
#include "Props.hh"
#include "properties/Coordinate.hh"
#include "properties/Indices.hh"
#include <atomic>
#include <functional>

using namespace cadabra;

// Is this the name of any kind of wildcard?
static bool has_wildcard(const std::string& name)
	{
	return !name.empty() && (name.back()=='?' || name.back()=='#' || name.back()=='@' || name.front()=='#');
	}

static uint32_t next_generation()
	{
	static std::atomic<uint32_t> last(0);
	return ++last;
	}

PatternStore::PatternStore(const Properties& p)
	: properties(p)
	, properties_version(p.version())
	, generation_(next_generation())
	, labelling(0)
	{
	}

void PatternStore::sync()
	{
	if(properties_version==properties.version())
		return;
	keys.clear();
	ids.clear();
	matches.clear();
	value_children.clear();
	tables.clear();
	index_values.clear();
	properties_version=properties.version();
	generation_=next_generation();
	}

bool PatternStore::current(const node_t *node) const
	{
	return (node->label.stamp >> 1)==generation_;
	}

pattern_t PatternStore::pattern_of(const Ex::iterator_base& it)
	{
	sync();
	return current(it.node) ? it.node->label.id : label(it.node);
	}

pattern_t PatternStore::label(node_t *node)
	{
	struct depth_t {
		int& depth;
		depth_t(int& d) : depth(d) { ++depth; }
		~depth_t() { --depth; }
		} depth(labelling);

	PatternKey k;
	describe(node, k);

	bool ignores_children=false;
	if(k.kind==PatternKey::kind_t::node) {
		// The children are collected in a buffer shared by all levels of the recursion.
		const size_t start=pending.size();
		for(node_t *ch=node->first_child; ch!=0; ch=ch->next_sibling) {
			const pattern_t id = current(ch) ? ch->label.id : label(ch);
			pending.push_back(id);
			}
		k.children.assign(pending.begin()+start, pending.end());
		pending.resize(start);
		}
	else if(k.kind==PatternKey::kind_t::sum || k.kind==PatternKey::kind_t::prod) {
		// Below an index, everything matters; see label_below_index.
		ignores_children = !node->label.is_set() || node->label.ignores_children();
		}
	else label_below_index(node);

	node->label.id    = find_or_add(std::move(k));
	node->label.stamp = 2*generation_ + (ignores_children ? 1 : 0);
	return node->label.id;
	}

void PatternStore::label_below_index(node_t *node)
	{
	// The type of an index can depend on everything below it, so a change anywhere below has
	// to clear its label. That works if all nodes there have a label which does not ignore
	// its children.
	for(node_t *ch=node->first_child; ch!=0; ch=ch->next_sibling) {
		label_below_index(ch);
		if(!current(ch))
			label(ch);
		ch->label.stamp=2*generation_;
		}
	}

pattern_t PatternStore::find_or_add(PatternKey&& k)
	{
	auto ins=ids.emplace(std::move(k), static_cast<pattern_t>(keys.size()));
	if(ins.second)
		keys.push_back(&ins.first->first);
	return ins.first->second;
	}

void PatternStore::describe(const node_t *node, PatternKey& k) const
	{
	const str_node& n=node->data;
	k.name=name_set.end();

	if(n.is_index() && has_wildcard(*n.name)) {
		k.kind=PatternKey::kind_t::index_wildcard;
		k.name=n.name;
		}
	else if(n.is_index()) {
		const Ex::iterator it(const_cast<node_t *>(node));
		const Indices *ind=properties.get<Indices>(it, false);
		if(ind) {
			k.kind=PatternKey::kind_t::index_typed;
			k.name=name_set.insert(ind->set_name).first;
			}
		else if(*n.name=="1" || properties.get<Coordinate>(it, true))
			k.kind=PatternKey::kind_t::index_value;
		else k.kind=PatternKey::kind_t::index_other;
		}
	else if(*n.name=="\\sum")  k.kind=PatternKey::kind_t::sum;
	else if(*n.name=="\\prod") k.kind=PatternKey::kind_t::prod;
	else {
		k.kind=PatternKey::kind_t::node;
		k.name=n.name;
		}
	}

bool PatternStore::could_match_(pattern_t rule, pattern_t object)
	{
	const bool ret=compare(key(rule), key(object));
	if(matches.size()<=rule)          matches.resize(keys.size());
	if(matches[rule].size()<=object)  matches[rule].resize(keys.size(), 0);
	matches[rule][object] = ret ? 1 : 2;
	return ret;
	}

bool PatternStore::compare(const PatternKey& rule, const PatternKey& object)
	{
	// This has to allow everything which Ex_comparator::compare and equal_subtree do.
	typedef PatternKey::kind_t kind_t;
	const bool object_sum_prod = object.kind==kind_t::sum || object.kind==kind_t::prod;

	switch(rule.kind) {
		case kind_t::index_wildcard:
			return true;

		case kind_t::sum:
		case kind_t::prod:
			return object.kind==rule.kind;

		case kind_t::index_other:
			// Not declared. Does not match an index with a type, but can have an Integer property.
			return object.kind==kind_t::index_other || object.kind==kind_t::index_value
			       || object.kind==kind_t::index_wildcard;

		case kind_t::index_value:
			return object.kind==kind_t::index_value || object.kind==kind_t::index_wildcard;

		case kind_t::index_typed: {
			// Matches indices of the same type and its values. The latter do not have to be in
			// the position of an index.
			if(object_sum_prod)
				return false;
			if(object.kind==kind_t::index_value || object.kind==kind_t::index_wildcard)
				return true;
			if(object.kind==kind_t::index_other)
				return values_of(&*rule.name).other_than_numbers();
			if(object.kind==kind_t::index_typed && object.name==rule.name)
				return true;
			if(object.kind==kind_t::node && *object.name=="1")
				return true;
			const index_values_t& values=values_of(&*rule.name);
			if(values.any) return true;
			return (object.kind==kind_t::node ? values.names : values.sets).count(&*object.name)>0;
			}

		case kind_t::node:
			break;
		}

	str_node name(rule.name);
	if(name.is_object_wildcard() || name.is_range_wildcard() || name.is_siblings_wildcard())
		return true;
	if(name.is_name_wildcard()) {
		if(object_sum_prod) return true;
		if(object.kind!=kind_t::node) return false;
		}
	else {
		if(object.kind!=kind_t::node) return false;
		if(rule.name!=object.name) {
			// A numbered symbol matches one ending in #, and the other way around.
			str_node other(object.name);
			if(!(name.is_autodeclare_wildcard() && other.is_numbered_symbol())
			      && !(other.is_autodeclare_wildcard() && name.is_numbered_symbol()))
				return false;
			}
		}

	// A wildcard for a range of children matches any number of them.
	for(pattern_t child: rule.children) {
		const PatternKey& k=key(child);
		if(k.kind==kind_t::node || k.kind==kind_t::index_wildcard) {
			str_node n(k.name);
			if(n.is_range_wildcard() || n.is_siblings_wildcard())
				return true;
			}
		}
	if(rule.children.size()!=object.children.size())
		return false;
	for(size_t i=0; i<rule.children.size(); ++i)
		if(!could_match(rule.children[i], object.children[i]))
			return false;
	return true;
	}

const PatternStore::index_values_t& PatternStore::values_of(const std::string *set_name)
	{
	auto ins=index_values.emplace(set_name, index_values_t());
	index_values_t& ret=ins.first->second;
	if(!ins.second) return ret;

	for(const auto& pat: properties.pats) {
		const Indices *ind=dynamic_cast<const Indices *>(pat.first);
		if(ind==0 || ind->set_name!=*set_name) continue;
		try {
			for(const Ex& value: ind->values(properties, pat.second->obj.begin())) {
				if(value.begin()==value.end()) continue;
				if(has_wildcard(*value.begin()->name)) ret.any=true;
				ret.names.insert(&*value.begin()->name);
				// Whether a value is an index can depend on its position.
				for(auto rel: { str_node::p_none, str_node::p_sub, str_node::p_super }) {
					Ex tmp(value);
					tmp.set_parent_rel(tmp.begin(), rel);
					const Indices *type=properties.get<Indices>(tmp.begin(), false);
					if(type)
						ret.sets.insert(&*name_set.insert(type->set_name).first);
					}
				}
			}
		catch(std::exception&) {
			ret.any=true;
			}
		}
	return ret;
	}

uint64_t PatternStore::position_label(const Ex::iterator& it)
	{
	if(labelling>0 || it->is_index()) return 0;

	// The positions of the children, three bits for each.
	uint64_t positions=0;
	int shift=0;
	for(const node_t *ch=it.node->first_child; ch!=0; ch=ch->next_sibling) {
		if(shift==30 || ch->data.fl.bracket!=str_node::b_none) return 0;
		positions|=uint64_t(ch->data.fl.parent_rel) << shift;
		shift+=3;
		}

	const pattern_t p=pattern_of(it);
	if(p>=value_children.size()) value_children.resize(keys.size(), 0);
	if(value_children[p]==0) {
		value_children[p]=2;
		for(pattern_t child: key(p).children) {
			const PatternKey& k=key(child);
			if(k.kind==PatternKey::kind_t::index_value || k.kind==PatternKey::kind_t::index_wildcard
			      || (k.kind==PatternKey::kind_t::node && (*k.name=="1" || has_wildcard(*k.name))))
				value_children[p]=1;
			}
		}
	if(value_children[p]==1) return 0;
	return (uint64_t(p)+1) << 32 | positions;
	}

bool PatternStore::position_label_suffices(const pattern& pat)
	{
	if(pat.obj.begin()==pat.obj.end()) return false;
	Ex::iterator top=pat.obj.begin();
	if(top->is_index() || has_wildcard(*top->name) || *top->name=="1") return false;
	if(pat.children_wildcard())
		return Ex::number_of_children(Ex::iterator(top.begin()))==0; // name{#}

	std::set<const std::string *> names;
	for(Ex::sibling_iterator ch=top.begin(); ch!=top.end(); ++ch) {
		// Only indices for which only the type matters; if a name occurs twice, it has to match the same index twice.
		if(!ch->is_index() || ch->fl.bracket!=str_node::b_none || Ex::number_of_children(ch)!=0) return false;
		if(*ch->name=="1" || has_wildcard(*ch->name) || !names.insert(&*ch->name).second)        return false;
		if(properties.get<Coordinate>(ch, true)) return false;
		const Indices *ind=properties.get<Indices>(ch, false);
		if(ind) {
			if(values_of(&*name_set.insert(ind->set_name).first).other_than_numbers())
				return false;
			}
		}
	return true;
	}

std::shared_ptr<RuleTable> PatternStore::rule_table(const std::vector<RuleTable::lhs_t>& rules)
	{
	auto fnd=tables.find(rules);
	if(fnd!=tables.end()) return fnd->second;
	if(tables.size()>=1000) tables.clear();
	return tables.emplace(rules, std::make_shared<RuleTable>(*this, rules)).first->second;
	}

size_t PatternStore::lhs_hash_t::operator()(const std::vector<RuleTable::lhs_t>& rules) const
	{
	size_t ret=rules.size();
	for(const auto& rule: rules) {
		ret=(ret ^ static_cast<size_t>(rule.kind))*0x9e3779b97f4a7c15ULL;
		for(pattern_t p: rule.patterns)
			ret=(ret ^ (ret >> 32) ^ p)*0x9e3779b97f4a7c15ULL;
		for(const auto& c: rule.contractions)
			for(uint32_t v: {c.factor1, c.child1, c.factor2, c.child2})
				ret=(ret ^ (ret >> 32) ^ v)*0x9e3779b97f4a7c15ULL;
		}
	return ret ^ (ret >> 32);
	}

RuleTable::RuleTable(PatternStore& s, const std::vector<lhs_t>& r)
	: store(s), rules(r), needs(r.size()), needs_contractions(r.size())
	{
	std::unordered_map<pattern_t, size_t> bit;
	for(size_t i=0; i<rules.size(); ++i) {
		if(rules[i].kind!=lhs_t::kind_t::prod && rules[i].kind!=lhs_t::kind_t::sum) continue;
		for(pattern_t p: rules[i].patterns) {
			auto ins=bit.emplace(p, children.size());
			if(ins.second) children.push_back(p);
			const uint32_t word=ins.first->second/64;
			const uint64_t mask=uint64_t(1) << (ins.first->second%64);
			auto need=needs[i].begin();
			while(need!=needs[i].end() && need->word!=word) ++need;
			if(need==needs[i].end())
				need=needs[i].insert(need, need_t{word, 0, 0});
			if(need->once & mask) need->twice|=mask;
			need->once|=mask;
			}
		}
	words=(children.size()+63)/64;

	// Give every different contraction a bit.
	std::vector<std::vector<size_t>> numbers(rules.size());
	for(size_t i=0; i<rules.size(); ++i) {
		for(const auto& c: rules[i].contractions) {
			contraction_t con{rules[i].patterns[c.factor1], rules[i].patterns[c.factor2], c.child1, c.child2};
			// The order of the factors does not matter.
			if(std::tie(con.pattern2, con.child2) < std::tie(con.pattern1, con.child1)) {
				std::swap(con.pattern1, con.pattern2);
				std::swap(con.child1, con.child2);
				}
			auto same = [&](const contraction_t& o) {
				return o.pattern1==con.pattern1 && o.pattern2==con.pattern2 && o.child1==con.child1 && o.child2==con.child2;
				};
			auto found = std::find_if(contractions.begin(), contractions.end(), same);
			numbers[i].push_back(found-contractions.begin());
			if(found==contractions.end()) contractions.push_back(con);
			}
		}
	contraction_words=(contractions.size()+63)/64;
	for(size_t i=0; i<rules.size(); ++i) {
		if(numbers[i].empty()) continue;
		needs_contractions[i].assign(contraction_words, 0);
		for(size_t n: numbers[i])
			needs_contractions[i][n/64]|=uint64_t(1) << (n%64);
		}
	}

void RuleTable::lhs_t::find_contractions(const Ex::iterator_base& prod)
	{
	contractions.clear();
	struct index_t {
		const std::string *name;
		uint32_t           factor, child;
		};
	std::vector<index_t> indices;
	uint32_t factor=0;
	for(auto *f=prod.node->first_child; f!=0; f=f->next_sibling, ++factor) {
		// With a pattern for any number of children, we do not know which child an index will match.
		bool fixed=true;
		for(auto *ch=f->first_child; ch!=0; ch=ch->next_sibling)
			if(ch->data.is_siblings_wildcard() || ch->data.is_range_wildcard() || ch->data.is_object_wildcard()
			   || ch->data.is_indexstar_wildcard() || ch->data.is_indexplus_wildcard() || ch->data.is_autodeclare_wildcard())
				fixed=false;
		if(!fixed) continue;
		uint32_t child=0;
		for(auto *ch=f->first_child; ch!=0; ch=ch->next_sibling, ++child) {
			if(!ch->data.is_index() || ch->first_child!=0) continue;
			for(const index_t& other: indices)
				if(other.factor!=factor && other.name==&*ch->data.name)
					contractions.push_back({other.factor, other.child, factor, child});
			indices.push_back({&*ch->data.name, factor, child});
			}
		}
	}

RuleTable::entry_t& RuleTable::entry(pattern_t p)
	{
	if(p>=entries.size()) {
		entries.resize(store.size());
		bits_.resize(store.size()*words, 0);
		}
	return entries[p];
	}

const std::vector<uint32_t>& RuleTable::rules_for(pattern_t p)
	{
	entry_t& e=entry(p);
	if(!e.rules_known) {
		const PatternKey::kind_t kind=store.key(p).kind;
		const bool index = kind!=PatternKey::kind_t::sum && kind!=PatternKey::kind_t::prod && kind!=PatternKey::kind_t::node;
		for(uint32_t i=0; i<rules.size(); ++i) {
			bool ok=true;
			switch(rules[i].kind) {
				case lhs_t::kind_t::any:    break;
				case lhs_t::kind_t::single: ok=store.could_match(rules[i].patterns[0], p); break;
				case lhs_t::kind_t::prod:   ok=index || kind==PatternKey::kind_t::prod; break;
				case lhs_t::kind_t::sum:    ok=index || kind==PatternKey::kind_t::sum; break;
				}
			if(ok) e.rules.push_back(i);
			}
		e.rules_known=true;
		}
	return e.rules;
	}

const uint64_t *RuleTable::bits(pattern_t p)
	{
	entry_t& e=entry(p);
	uint64_t *ret=bits_.data()+p*words;
	if(!e.bits_known) {
		for(size_t i=0; i<children.size(); ++i)
			if(store.could_match(children[i], p))
				ret[i/64]|=uint64_t(1) << (i%64);
		e.bits_known=true;
		}
	return ret;
	}

const std::vector<uint64_t>& RuleTable::ends(pattern_t p)
	{
	entry_t& e=entry(p);
	if(!e.ends_known) {
		const size_t size=2*contraction_words;
		auto add = [&](uint32_t child, size_t number, bool second) {
			if(e.ends.size()<(child+1)*size) e.ends.resize((child+1)*size, 0);
			e.ends[child*size+(second?contraction_words:0)+number/64]|=uint64_t(1) << (number%64);
			};
		for(size_t i=0; i<contractions.size(); ++i) {
			if(store.could_match(contractions[i].pattern1, p)) add(contractions[i].child1, i, false);
			if(store.could_match(contractions[i].pattern2, p)) add(contractions[i].child2, i, true);
			}
		e.ends_known=true;
		}
	return e.ends;
	}

void RuleTable::collect_contractions(const Ex::iterator_base& it, children_t& ret)
	{
	const size_t cw=contraction_words;
	ret.contractions.assign(cw, 0);
	ret.indices.clear();
	for(auto *f=it.node->first_child; f!=0; f=f->next_sibling) {
		const std::vector<uint64_t>& e=ends(store.pattern_of(Ex::iterator(f)));
		const uint64_t *here=e.data(), *last=here+e.size();
		for(auto *ch=f->first_child; ch!=0 && here!=last; ch=ch->next_sibling, here+=2*cw) {
			const std::string *name=&*ch->data.name;
			for(const auto& other: ret.indices)
				if(other.name==name && other.factor!=f)
					for(size_t w=0; w<cw; ++w)
						ret.contractions[w]|=(other.ends[w] & here[cw+w]) | (other.ends[cw+w] & here[w]);
			ret.indices.push_back({name, f, here});
			}
		}
	ret.contractions_known=true;
	}

bool RuleTable::has_contractions(uint32_t rule, const Ex::iterator_base& prod, children_t& c)
	{
	const std::vector<uint64_t>& need=needs_contractions[rule];
	if(need.empty()) return true;
	if(!c.contractions_known) collect_contractions(prod, c);
	for(size_t w=0; w<contraction_words; ++w)
		if((need[w] & ~c.contractions[w])!=0)
			return false;
	return true;
	}

void RuleTable::collect(const Ex::iterator_base& it, children_t& ret)
	{
	ret.contractions_known=false;
	ret.once.assign(words, 0);
	ret.twice.assign(words, 0);
	if(words==0) return;
	for(auto *ch=it.node->first_child; ch!=0; ch=ch->next_sibling) {
		const uint64_t *b=bits(store.pattern_of(Ex::iterator(ch)));
		for(size_t w=0; w<words; ++w) {
			ret.twice[w]|=ret.once[w] & b[w];
			ret.once[w] |=b[w];
			}
		}
	}

bool RuleTable::has_needed(uint32_t rule, const children_t& c) const
	{
	for(const need_t& n: needs[rule])
		if((n.once & ~c.once[n.word])!=0 || (n.twice & ~c.twice[n.word])!=0)
			return false;
	return true;
	}

const PatternKey& PatternStore::key(pattern_t id) const
	{
	return *keys.at(id);
	}

size_t PatternStore::size() const
	{
	return keys.size();
	}

uint32_t PatternStore::generation()
	{
	sync();
	return generation_;
	}

pattern_t PatternStore::compute(const node_t *node)
	{
	PatternKey k;
	describe(node, k);
	if(k.kind==PatternKey::kind_t::node)
		for(const node_t *ch=node->first_child; ch!=0; ch=ch->next_sibling)
			k.children.push_back(compute(ch));
	return find_or_add(std::move(k));
	}

bool PatternStore::consistent_(const node_t *node)
	{
	if(current(node) && node->label.id!=compute(node))
		return false;
	const bool need_children = node->label.is_set() && !node->label.ignores_children();
	for(const node_t *ch=node->first_child; ch!=0; ch=ch->next_sibling) {
		if(need_children && !ch->label.is_set())
			return false;
		if(!consistent_(ch))
			return false;
		}
	return true;
	}

bool PatternStore::consistent(const Ex::iterator_base& it)
	{
	sync();
	return consistent_(it.node);
	}

void PatternStore::debug_check(const Ex::iterator& it)
	{
	if(!consistent(it))
		throw InternalError("Inconsistent pattern labels");
	Ex::iterator walk=it, end=it;
	end.skip_children();
	++end;
	for(; walk!=end; ++walk)
		pattern_of(walk);
	}

size_t PatternStore::key_hash_t::operator()(const PatternKey& k) const
	{
	auto combine = [](size_t seed, size_t value) {
		return seed ^ (value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2));
		};
	size_t ret=static_cast<size_t>(k.kind);
	// Names are unique in name_set, so the address of the string will do.
	if(k.name!=name_set.end())
		ret=combine(ret, std::hash<const std::string *>()(&*k.name));
	for(pattern_t child: k.children)
		ret=combine(ret, child);
	return ret;
	}

bool PatternStore::key_equal_t::operator()(const PatternKey& one, const PatternKey& two) const
	{
	return one.kind==two.kind && one.name==two.name && one.children==two.children;
	}
