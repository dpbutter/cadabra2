#include "PatternStore.hh"
#include "Exceptions.hh"
#include "Props.hh"
#include "properties/Indices.hh"
#include <atomic>
#include <functional>

using namespace cadabra;

static uint32_t next_generation()
	{
	static std::atomic<uint32_t> last(0);
	return ++last;
	}

PatternStore::PatternStore(const Properties& p)
	: properties(p)
	, properties_version(p.version())
	, generation_(next_generation())
	{
	}

void PatternStore::sync()
	{
	if(properties_version==properties.version())
		return;
	keys.clear();
	ids.clear();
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

	if(*n.name=="\\sum")       k.kind=PatternKey::kind_t::sum;
	else if(*n.name=="\\prod") k.kind=PatternKey::kind_t::prod;
	else if(n.is_index()) {
		const Indices *ind=properties.get<Indices>(Ex::iterator(const_cast<node_t *>(node)), false);
		if(ind) {
			k.kind=PatternKey::kind_t::index_typed;
			k.name=name_set.insert(ind->set_name).first;
			}
		else k.kind=PatternKey::kind_t::index_other;
		}
	else {
		k.kind=PatternKey::kind_t::node;
		k.name=n.name;
		}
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
