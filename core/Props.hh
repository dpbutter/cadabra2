/*

Cadabra: a field-theory motivated computer algebra system.
Copyright (C) 2001-2014  Kasper Peeters <kasper.peeters@phi-sci.com>

This program is free software: you can redistribute it and/or
modify it under the terms of the GNU General Public License as
	published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.

*/

// Classes handling storage of property information. Actual property
// implementations are in the properties directory in separate files.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <list>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>
#include "Storage.hh"

namespace cadabra {

	class Properties;
	class Kernel;
	class Accent;
	class LaTeXForm;
	class Ex_comparator;
	class PatternStore;
	
	class pattern {
		public:
			pattern();
			pattern(const Ex&);

			/// Match a pattern to an expression. If ignore_parent_rel is
			/// true, this will match regardless of the parent_rel of the
			/// top node. If ignore_properties is true, property
			/// information will not be used to match symbols anywhere
			/// (in which case A_{a} and A_{b} will no longer match even
			/// when 'a' and 'b' have the same Indices property, for
			/// example). The latter feature is mostly used to do pattern
			/// matching when the property for which we need it cannot
			/// rely on such child node properties, e.g. Accent; see the
			/// specialisation in get below.
			
			bool match(const Properties&, const Ex::iterator&, bool ignore_parent_rel=false, bool ignore_properties=false) const;
			bool children_wildcard() const;

			/// As `match`, but using a comparator object which is
			/// externally provided, so that the caller can use
			/// the found pattern map.
			bool match_ext(const Properties&, const Ex::iterator&, Ex_comparator& comp, bool ignore_parent_rel=false, bool ignore_properties=false) const;

			/// Most patterns are a single node which is not a wildcard,
			/// e.g. the `m` of `{m,n}::Indices`, or accept any child
			/// nodes, e.g. `\delta{#}`. If this is such a pattern, and the node has the same name, whether they
			/// match can be decided without a comparator. In that case
			/// return true and put in `result` what `match` would
			/// return; otherwise return false.
			bool match_simple(const Ex::iterator&, bool ignore_parent_rel, bool& result) const;
			bool is_simple() const { return simple_!=simple_t::no; }

			/// The pattern; do not modify after construction.
			Ex obj;

		private:
			enum class simple_t {
				no,       // needs the general matcher
				symbol,   // single node, not an index
				index,    // single node with a sub- or superscript parent_rel
				any_children // name{#}, matches every node with this name
				};
			simple_t simple_;
		};

	/// Arguments to properties get parsed into a keyval_t structure.

	class keyval_t {
		public:
			typedef std::pair<std::string, Ex> kvpair_t;
			typedef std::list<kvpair_t>        kvlist_t;

			typedef kvlist_t::const_iterator const_iterator;
			typedef kvlist_t::iterator       iterator;
			typedef kvpair_t value_type;

			const_iterator find(const std::string&) const;
			iterator       find(const std::string&);
			const_iterator begin() const;
			const_iterator end() const;
			void           push_back(const kvpair_t&);
			void           erase(iterator);

		private:
			kvlist_t keyvals;
		};

	/// \ingroup core
	///
	/// Base class for all properties, handling argument parsing and
	/// defining the interface.
	///
	/// Properties can have arguments. Parsing of these is done in the
	/// properties object itself, with the use of some helper functions.
	/// Parsing is done by implementing the virtual function
	/// property::parse(const Kernel&, keyval_t&). The argument is a
	/// container class which represents the arguments passed to the
	/// property as key/value pairs keyval_t type.
	///
	/// Properties will be asked to check that they can be associated to a
	/// given pattern through the virtual property::validate(const
	/// Properties&, const Ex&) function. The
	// default implementation returns true for any pattern.
	///
	/// FIXME: the above two need to be merged, because parse may need access
	/// to the actual pattern tree, and once we are there, we may as well
	/// do checking.
	/// HOWEVER: in TableauSymmetry.cc:
	/// FIXME: we get the wrong pattern in case of a list! We should have
	/// been fed each individual item in the list, not the list itself.
	///
	/// This suggests that we should be calling once for every pattern, but
	/// that is wasteful in case we are just parsing arguments. Can we really
	/// avoid calling parse for every pattern?
	///
	/// {A_{m n}, A_{m n p}, A_{m n p q}}::TableauSymmetry(shape={2,1}, indices={0,1,2}).
	///
	/// leads to a problem, because the property needs to setup its internal
	/// structures but also verify that these can match all objects in the
	/// same way.
	///
	///
	/// Make all identical properties point to the same property object, so
	/// that normal and list properties become pretty much identical.


	class property {
		public:
			property(bool hidden=false);
			virtual ~property() {};

			// Parse the argument tree into key-value pairs. Returns false on error.
			bool                parse_to_keyvals(const Ex&, keyval_t&);

			// Use the pre-parsed arguments in key/value form to set parameters.
			// Parses universal arguments by default. Will be called once for
			// every property; assigning a non-list property to multiple patterns
			// still calls this only once.
			// FIXME: failure to call
			// into superclass may lead to problems for labelled properties.
			virtual bool        parse(Kernel&, keyval_t& keyvals);

			// New entry point, which also passes the Ex of the pattern, so that
			// the property itself can inject other properties automatically (e.g.
			// declare an InverseMetric if a Metric is declared).
			virtual bool        parse(Kernel&, std::shared_ptr<Ex>, keyval_t& keyvals);

			// Check whether the property can be associated with the pattern.
			// Throw an error if validation fails. Needs access to all other
			// declared properties so that it can understand what the pattern
			// means (which objects are indices etc.).
			//
			// This is currently also the point where properties are allowed
			// to insert other, related properties (see e.g. `Indices`), and form
			// that reason the Kernel parameter is not const. FIXME: split and
			// then make Kernel const again).
			virtual void        validate(Kernel&, std::shared_ptr<Ex>) const;

			/// Display the property on the stream
			//		virtual void        display(std::ostream&) const;

			/// Generate a LaTeX representation of the property, assuming LaTeX
			/// is in text mode (so it needs dollar symbols to switch to maths).
			virtual void        latex(std::ostream&) const;

			virtual std::string name() const=0;
			virtual std::string unnamed_argument() const;

			// To compare properties we sometimes need to compare their variables, not only
			// their type. The following function needs to be overridden in all properties
			// for which comparison by type is not sufficient to establish equality.
			//
			//   id_match:    only one of these properties can be registered, but their data is not the same
			//   exact_match: these properties are exactly identical
			enum match_t { no_match, id_match, exact_match };
			virtual match_t equals(const property *) const;

			/// Properties can be hidden because they only make sense to the
			/// system; they will not be printed when the user asks for a list
			/// of properties.
			void hidden(bool h);
			bool hidden(void) const;

		private:
			bool                parse_one_argument(Ex::iterator arg, keyval_t& keyvals);
			bool hidden_;

			/// Memoised results of `dynamic_cast` from this property to
			/// other property types, keyed on the address of the target
			/// `type_info`; see `property_cast`. The dynamic type of a
			/// property object never changes, so entries never go
			/// stale. A failed cross-cast on the property hierarchy
			/// (virtual and multiple inheritance) is expensive, and the
			/// property lookup in `Properties::get` does very many of
			/// them. Copies of a property start with an empty cache.
			/// Not thread-safe (nor is the rest of `Properties`).
			class cast_cache_t {
				public:
					cast_cache_t() {}
					cast_cache_t(const cast_cache_t&) {}
					cast_cache_t& operator=(const cast_cache_t&) { return *this; }

					std::vector<std::pair<const std::type_info *, const void *>> entries;
				};
			mutable cast_cache_t cast_cache_;

			template<class T> friend const T* property_cast(const property *);
		};

	/// Equivalent to `dynamic_cast<const T *>(p)` for a property
	/// pointer `p`, but caching the result in the property object, so
	/// that repeated casts to the same type are cheap. Note that
	/// `typeid(T)` can have different addresses in different shared
	/// objects; that only leads to duplicate cache entries, never to
	/// wrong results.

	template<class T>
	inline const T* property_cast(const property *p)
		{
		const std::type_info *key=&typeid(T);
		for(const auto& e: p->cast_cache_.entries)
			if(e.first==key)
				return static_cast<const T *>(e.second);
		const T *ret=dynamic_cast<const T *>(p);
		p->cast_cache_.entries.emplace_back(key, static_cast<const void *>(ret));
		return ret;
		}

	class labelled_property : virtual public property {
		public:
			virtual bool parse(Kernel&, std::shared_ptr<Ex>, keyval_t&) override;
			std::string label;
		};

	/// Something cannot be both a list property and a normal property at
	/// the same time, so we can safely inherit without virtual.

	class list_property : public property {
		public:
		};

	/// If a property X derives from Inherit<Y>, and get<Y> is called on
	/// an object which has an X property (but no Y property), then the
	/// get<Y> will look at the non-index child of the object to see if
	/// that has a Y property.  FIXME: need to decided what to do if there
	/// are more non-index children.

	template<class T>
	class Inherit : virtual public property {
		public:
			virtual ~Inherit() {};
			virtual std::string name() const
				{
//				T tmp;
				// T can be abstract, so we cannot instantiate. Maybe use typeid,
				// but then we need to be careful about name mangling.
				return std::string("Inherit");
				};
		};

	/// PropertyInherit is like Inherit<T> for all properties. This is very
	/// generic and almost never really useful.

	class PropertyInherit : virtual public property {
		public:
			virtual std::string name() const
				{
				return std::string("PropertyInherit");
				};
		};

	/// \ingroup core
	///
	/// Class holding a collection of properties attached to expressions.
	/// Symbols and expressions do not have a default meaning in
	/// Cadabra. They get their meaning by attaching properties to
	/// them. When the core manipulator calls an algorithm object, it
	/// passes an instance of the Properties class along with the
	/// expression tree on which to act, so that the algorithm can figure
	/// out what the symbols in the expression tree mean.

	class Properties {
		public:
			Properties();
			Properties(const Properties&) = delete;
			Properties& operator=(const Properties&) = delete;
			~Properties();

			// Registering property types.
			class registered_property_map_t {
				public:
					~registered_property_map_t();

					typedef std::map<std::string, property* (*)()> internal_property_map_t;
					typedef internal_property_map_t::iterator iterator;

					internal_property_map_t store;
				};

			/// Registering properties.  When inserting a property or
			/// list_property, ownership of the property gets transferred to
			/// this class.

			void                          register_property(property* (*)(), const std::string& name);
			registered_property_map_t     registered_properties;
			typedef std::pair<pattern *, const property *>  pat_prop_pair_t;

			/// We keep two multi-maps: one from the pattern to the property (roughly) and
			/// one from the property to the pattern. These are both multi-maps because
			/// one pattern can have multiple properties assigned to it, and one property can
			/// be assigned to multiple properties.
			///
			/// When we delete properties, we check the pats map to see if the reference count
			/// for that property has dropped to zero.
			typedef std::multimap<nset_t::iterator, pat_prop_pair_t, nset_it_less>  property_map_t;
			typedef std::multimap<const property *, pattern *>                      pattern_map_t;

			/// Register a property for the indicated Ex. Takes both normal and list
			/// properties and works out which insert calls to make. The property ownership
			/// is transferred to us on using this call.
			std::string master_insert(Ex proptree, const property *thepropbase);

			void        clear();

			/// Use the labels from this store to find the results of earlier lookups. The store has to
			/// be one for this object.
			void        set_pattern_store(PatternStore *);

			/// Counter which changes whenever the property dictionary
			/// (`props` or `pats`) changes. Used to invalidate caches.
			uint64_t    version() const;

			/// The following two maps own the pointers to the properties and patterns stored
			/// in them; use clear() to clean up. Note that pointers can sit in in more than one
			/// entry in this map (when they are pointing to list_property objects, which are
			/// shared between patterns). Only modify them through the member
			/// functions of this class, since lookups are cached (see `version()`).
			property_map_t  props;  // pattern -> property
			pattern_map_t   pats;   // property -> pattern; for list properties, patterns are stored here in order

			/// Normal search: given a pattern, get its property if any.
			template<class T> const T*  get(Ex::iterator, bool ignore_parent_rel=false) const;
			template<class T> const T*  get(Ex::iterator, int& serialnum, bool doserial=true, bool ignore_parent_rel=false) const;
			/// Ditto for labelled properties
			template<class T> const T*  get(Ex::iterator, const std::string& label) const;
			template<class T> const T*  get(Ex::iterator, int& serialnum, const std::string& label, bool doserial=true) const;
			/// For list properties: given two patterns, get a common property.
			template<class T> const T*  get(Ex::iterator, Ex::iterator, bool ignore_parent_rel=false) const;
			template<class T> const T*  get(Ex::iterator, Ex::iterator, int&, int&, bool ignore_parent_rel=false) const;

			/// General property finder, which will return not only the property but also
			/// the pattern which matched the given node. All 'get' functions above call
			/// this function; all functionality is contained in here.
			template<class T>
			std::pair<const T*, const pattern *> get_with_pattern(Ex::iterator, int& serialnum,
																					const std::string& label,
																					bool doserial=true, bool ignore_parent_rel=false) const;

			template<class T>
			std::pair<const T*, const pattern *> get_with_pattern_ext(Ex::iterator, Ex_comparator&, int& serialnum,
																					const std::string& label,
																					bool doserial=true, bool ignore_parent_rel=false) const;

			// Get the outermost node which has the given property attached, i.e. go down through
			// all (if any) nodes which have just inherited the property.
			template<class T> Ex::iterator head(Ex::iterator, bool ignore_parent_rel=false) const;

			// Inverse search: given a property type, get a pattern which has this property.
			// When given an iterator, it starts to search in the property
			// map from this particular point. Note: this searches on property type, not exact property.
			//		template<class T>
			//		property_map_t::iterator      get_pattern(property_map_t::iterator=props.begin());

			// Equivalent search: given a node, get a pattern of equivalents.
			//		property_map_t::iterator      get_equivalent(Ex::iterator,
			//																	  property_map_t::iterator=props.begin());

		private:
			/// The property entries for a given node name which can be
			/// cast to a given property type T, in the order in which
			/// `get_with_pattern_ext` has to try them (non-wildcard
			/// patterns first, then patterns with a range wildcard as
			/// only child), together with the result of that cast. The
			/// `inherits` flag records whether any entry for this name
			/// is a `PropertyInherit` or `Inherit<T>`.
			struct prop_candidate_t {
				const pattern  *pat;
				const property *prop;
				const void     *cast;  // `property_cast<T>(prop)`
				};
			struct prop_candidates_t {
				std::vector<prop_candidate_t> list;
				bool                          inherits=false;

				/// Results of earlier lookups, by the `position_label` of the node (or of both nodes). Only
				/// used if that decides which candidate matches, and there is one which needs a comparator.
				enum class labels_t : uint8_t { unknown, use, no };
				mutable labels_t labels=labels_t::unknown, labels_pair=labels_t::unknown;
				/// Position in `list` of the candidate which matches, or -1.
				mutable std::unordered_map<uint64_t, int> found[2]; // for ignore_parent_rel=false, true
				struct pair_result_t {
					const void *cast;
					int         serialnum1, serialnum2;
					};
				struct pair_hash {
					size_t operator()(const std::pair<uint64_t, uint64_t>& k) const
						{
						const uint64_t h=(k.first*0x9E3779B97F4A7C15ull ^ k.second)*0xC2B2AE3D27D4EB4Full;
						return h ^ (h >> 32);
						}
					};
				mutable std::unordered_map<std::pair<uint64_t, uint64_t>, pair_result_t, pair_hash> found_pair[2];
				};
			/// Can the results of lookups with these candidates be found by label?
			bool use_labels(const prop_candidates_t&) const;
			/// Ditto, if any of the properties of the node are inherited from its children.
			template<class T> bool use_labels_pair(const prop_candidates_t&) const;
			PatternStore *patterns_=0;
			struct candidate_key_hash {
				size_t operator()(const std::pair<const void *, const void *>& k) const
					{
					return std::hash<const void *>()(k.first) ^ (std::hash<const void *>()(k.second)*1000003u);
					}
				};
			typedef std::unordered_map<std::pair<const void *, const void *>, prop_candidates_t,
			                           candidate_key_hash> candidate_cache_t;

			/// Return the (cached) candidates for node name `name` and
			/// property type T. The cache is keyed on the address of
			/// the name in `name_set` and on `typeid(T)`, and is
			/// dropped as a whole whenever `version()` changes. The
			/// returned reference stays valid until then (adding
			/// entries to an `unordered_map` does not invalidate
			/// references to other entries, so lookups can nest).
			template<class T> const prop_candidates_t& candidates(nset_t::iterator name) const;

			/// The part of `get` for two objects which does the matching.
			template<class T> const T *get_pair(Ex::iterator, Ex::iterator, int&, int&, bool ignore_parent_rel) const;
			/// See `PatternStore`.
			uint64_t position_label(const Ex::iterator&) const;
			bool     all_by_label(const prop_candidates_t&) const;
			/// Throw an exception if the candidate at this position (-1 for none) is not the one which
			/// matches. For debugging.
			void     check_found(const Ex::iterator&, const prop_candidates_t&, int, bool ignore_parent_rel) const;

			/// `get_with_pattern_ext` for given candidates (those of
			/// `it->name_only()`), so that `get_with_pattern` looks them
			/// up only once. If the comparator pointer is null, the
			/// caller does not need the pattern map, so simple patterns
			/// are matched without a comparator, and one is taken from
			/// the pool only if another pattern needs it.
			template<class T>
			std::pair<const T*, const pattern *> get_with_pattern_cands(Ex::iterator, Ex_comparator *,
																							const prop_candidates_t&, int& serialnum,
																							const std::string& label,
																							bool doserial, bool ignore_parent_rel) const;

			mutable candidate_cache_t cand_cache_;

			/// Direct-mapped cache in front of `cand_cache_`: a key can only be in one slot, and
			/// on a miss, that slot is overwritten. Points into `cand_cache_` (which does not move
			/// its elements), so it has to be cleared together with it.
			struct candidate_slot_t {
				const void              *name=0, *type=0;
				const prop_candidates_t *candidates=0;
				};
			static constexpr size_t cand_slots_size_=1024; // a power of 2
			static size_t candidate_slot(const void *name, const void *type)
				{
				// Multiply to spread the bits of both addresses (Fibonacci hashing). The lowest
				// bits of the product are not well mixed, so use some from the upper half.
				uint64_t h=(reinterpret_cast<uintptr_t>(name)^(reinterpret_cast<uintptr_t>(type)<<20))*0x9E3779B97F4A7C15ull;
				return (h>>32) & (cand_slots_size_-1);
				}
			mutable std::array<candidate_slot_t, cand_slots_size_> cand_slots_;
			mutable uint64_t          cand_cache_version_;
			uint64_t                  version_;

			/// Call after every change to `props` or `pats`. Must be
			/// called after the change is complete: `insert_prop` runs
			/// property lookups (through pattern matching) before it
			/// edits the maps, and those lookups refill the caches.
			void           dictionary_changed();

			/// Comparator objects for property lookups are reused,
			/// since constructing one for every `get` is expensive.
			mutable std::vector<Ex_comparator *> comparator_pool_;

			// Insert a property. Do not use this directly, use the public
			// interface `master_insert` instead.
			void insert_prop(const Ex&, const property *);
			void insert_list_prop(const std::vector<Ex>&, const list_property *);
			bool check_label(const property *, const std::string&) const;
			bool check_label(const labelled_property *, const std::string&) const;			
			// Search through pointers
			bool has(const property *, Ex::iterator);
			// Find serial number of a pattern in a given list property
			int  serial_number(const property *, const pattern *) const;
			Ex_comparator *create_comparator() const;
			void           destroy_comparator(Ex_comparator *) const;			

			/// Holds a comparator from the pool, taken at first use and
			/// put back on destruction.
			class pooled_comparator {
				public:
					pooled_comparator(const Properties& p) : props_(p), comp_(0) {}
					~pooled_comparator() { if(comp_) props_.destroy_comparator(comp_); }
					pooled_comparator(const pooled_comparator&) = delete;
					pooled_comparator& operator=(const pooled_comparator&) = delete;

					Ex_comparator& get()
						{
						if(!comp_) comp_=props_.create_comparator();
						return *comp_;
						}
				private:
					const Properties& props_;
					Ex_comparator    *comp_;
				};
		};

	template<class T>
	const Properties::prop_candidates_t& Properties::candidates(nset_t::iterator name) const
		{
		if(cand_cache_version_!=version_) {
			cand_cache_.clear();
			cand_slots_.fill(candidate_slot_t());
			cand_cache_version_=version_;
			}
		auto key=std::make_pair(static_cast<const void *>(&*name), static_cast<const void *>(&typeid(T)));
		candidate_slot_t& slot=cand_slots_[candidate_slot(key.first, key.second)];
		if(slot.name==key.first && slot.type==key.second)
			return *slot.candidates;

		auto fnd=cand_cache_.find(key);
		if(fnd!=cand_cache_.end()) {
			slot={key.first, key.second, &fnd->second};
			return fnd->second;
			}

		prop_candidates_t cands;
		std::pair<property_map_t::const_iterator, property_map_t::const_iterator> pit=props.equal_range(name);
		// Go through the entries twice: first collect the patterns which do not
		// have wildcards, then the wildcard patterns.
		for(int pass=0; pass<2; ++pass) {
			bool wildcards=(pass==1);
			for(auto walk=pit.first; walk!=pit.second; ++walk) {
				if(wildcards!=(*walk).second.first->children_wildcard())
					continue;
				const property *prop=(*walk).second.second;
				const T *cast=property_cast<T>(prop);
				if(cast)
					cands.list.push_back(prop_candidate_t{(*walk).second.first, prop, static_cast<const void *>(cast)});
				if(property_cast<PropertyInherit>(prop))
					cands.inherits=true;
				else if(property_cast<Inherit<T>>(prop))
					cands.inherits=true;
				}
			}
		const prop_candidates_t& ret=cand_cache_.emplace(key, std::move(cands)).first->second;
		slot={key.first, key.second, &ret};
		return ret;
		}

	template<class T>
	const T* Properties::get(Ex::iterator it, bool ignore_parent_rel) const
		{
		int tmp;
		return get<T>(it, tmp, false, ignore_parent_rel);
		}

	template<class T>
	const T* Properties::get(Ex::iterator it, int& serialnum, bool doserial, bool ignore_parent_rel) const
		{
		auto ret = get_with_pattern<T>(it, serialnum, "", doserial, ignore_parent_rel);
		return ret.first;
		}

	template<class T>
	std::pair<const T*, const pattern *> Properties::get_with_pattern(Ex::iterator it, int& serialnum, const std::string& label,
																							bool doserial, bool ignore_parent_rel) const
		{
		// Most lookups find no property of the requested type at all; in that
		// case we do not need a comparator.
		const prop_candidates_t& cands=candidates<T>(it->name_only());
		if(cands.list.empty() && (!cands.inherits || std::is_same<T, LaTeXForm>::value))
			return std::pair<const T*, const pattern *>(0, 0);

		return get_with_pattern_cands<T>(it, 0, cands, serialnum, label, doserial, ignore_parent_rel);
		}

	template<class T>
	std::pair<const T*, const pattern *> Properties::get_with_pattern_ext(Ex::iterator it, Ex_comparator& comp,
																								 int& serialnum, const std::string& label,
																								 bool doserial, bool ignore_parent_rel) const
		{
		return get_with_pattern_cands<T>(it, &comp, candidates<T>(it->name_only()), serialnum, label, doserial, ignore_parent_rel);
		}

	template<class T>
	std::pair<const T*, const pattern *> Properties::get_with_pattern_cands(Ex::iterator it, Ex_comparator *comp,
																								   const prop_candidates_t& cands,
																								   int& serialnum, const std::string& label,
																								   bool doserial, bool ignore_parent_rel) const
		{
		std::pair<const T*, const pattern *> ret;
		ret.first=0;
		ret.second=0;
		bool inherits=false;
		const prop_candidate_t *found_cand=0;

		// For some properties, we cannot lookup properties lower down the
		// tree, because it would lead to an endless recursion (and it would
		// not make sense anyway). At the moment, this is only for Accent.
		bool ignore_properties=false;
		if(std::is_same<T, Accent>::value)
			ignore_properties=true;
		
		// First look for properties of the node itself. The candidates are
		// the entries for this name which have a property of type T,
		// non-wildcard patterns first; only their patterns need matching.
		bool known_absent=false;
		const uint64_t node_label = (comp==0 && label.empty() && !ignore_properties && use_labels(cands)) ? position_label(it) : 0;
		if(node_label!=0) {
			auto known=cands.found[ignore_parent_rel].find(node_label);
			if(known!=cands.found[ignore_parent_rel].end()) {
				if(known->second>=0) {
					const auto& cand=cands.list[known->second];
					ret.first=static_cast<const T *>(cand.cast);
					ret.second=cand.pat;
					if(doserial)
						serialnum=serial_number( cand.prop, cand.pat );
					}
#ifdef CADABRA_DEBUG_LABELS
				check_found(it, cands, known->second, ignore_parent_rel);
#endif
				if(ret.first || !cands.inherits || std::is_same<T, LaTeXForm>::value)
					return ret;
				known_absent=true;
				}
			}

		pooled_comparator pooled(*this);
		for(const auto& cand: cands.list) {
			if(known_absent) break;
			bool matches;
			if(comp || !cand.pat->match_simple(it, ignore_parent_rel, matches))
				matches=cand.pat->match_ext(*this, it, comp ? *comp : pooled.get(), ignore_parent_rel, ignore_properties);
			if(matches) {
				ret.second=cand.pat;
				ret.first=static_cast<const T *>(cand.cast);
				if(!check_label(ret.first, label))
					ret.first=0;
				else {
					if(doserial)
						serialnum=serial_number( cand.prop, cand.pat );
					found_cand=&cand;
					break;
					}
				}
			}
		if(node_label!=0 && !known_absent)
			cands.found[ignore_parent_rel][node_label]=ret.first ? static_cast<int>(found_cand-cands.list.data()) : -1;
		inherits=cands.inherits;

		// Do not walk down the tree if the property cannot be passed up the tree.
		// FIXME: see issue/259.
		if(std::is_same<T, LaTeXForm>::value)
			inherits=false;
		
		// If no property was found, figure out whether a property is inherited from a child node.
		if(!ret.first && inherits) {
			//		std::cout << "no match but perhaps inheritance?" << std::endl;
			Ex::sibling_iterator sib=it.begin();
			while(sib!=it.end()) {
				std::pair<const T*, const pattern *> tmp=get_with_pattern<T>((Ex::iterator)(sib), serialnum, label, doserial);
				if(tmp.first) {
					ret=tmp;
					break;
					}
				++sib;
				}
			}

		//	std::cout << ret << std::endl;
		return ret;
		}

	template<class T>
	const T* Properties::get(Ex::iterator it, const std::string& label) const
		{
		int tmp;
		return get<T>(it, tmp, label, false);
		}

	template<class T>
	const T* Properties::get(Ex::iterator it, int& serialnum, const std::string& label, bool doserial) const
		{
		auto ret=get_with_pattern<T>(it, serialnum, label, doserial, false);
		return ret.first;
		}

	template<class T>
	const T* Properties::get(Ex::iterator it1, Ex::iterator it2, bool ignore_parent_rel) const
		{
		int tmp1, tmp2;
		return get<T>(it1,it2,tmp1,tmp2, ignore_parent_rel);
		}

	template<class T>
	bool Properties::use_labels_pair(const prop_candidates_t& cands) const
		{
		typedef typename prop_candidates_t::labels_t labels_t;
		if(cands.labels_pair==labels_t::unknown)
			cands.labels_pair = !cands.inherits && all_by_label(cands) ? labels_t::use : labels_t::no;
		return cands.labels_pair==labels_t::use;
		}

	template<class T>
	const T* Properties::get(Ex::iterator it1, Ex::iterator it2, int& serialnum1, int& serialnum2, bool ignore_parent_rel) const
		{
		const prop_candidates_t& cands1=candidates<T>(it1->name_only());
		// Without a property for the first object, there is nothing which they can have in common.
		if(cands1.list.empty() && !cands1.inherits) return 0;

		const prop_candidates_t& cands2=candidates<T>(it2->name_only());
		std::pair<uint64_t, uint64_t> labels(0, 0);
		if(use_labels_pair<T>(cands1) && use_labels_pair<T>(cands2)) {
			labels.first=position_label(it1);
			if(labels.first!=0)
				labels.second=position_label(it2);
			}
		if(labels.second==0)
			return get_pair<T>(it1, it2, serialnum1, serialnum2, ignore_parent_rel);

		auto known=cands1.found_pair[ignore_parent_rel].find(labels);
		if(known==cands1.found_pair[ignore_parent_rel].end()) {
			typename prop_candidates_t::pair_result_t result={0, 0, 0};
			result.cast=get_pair<T>(it1, it2, result.serialnum1, result.serialnum2, ignore_parent_rel);
			known=cands1.found_pair[ignore_parent_rel].emplace(labels, result).first;
			}
#ifdef CADABRA_DEBUG_LABELS
		int s1=0, s2=0;
		if(get_pair<T>(it1, it2, s1, s2, ignore_parent_rel)!=static_cast<const T *>(known->second.cast)
		      || s1!=known->second.serialnum1 || s2!=known->second.serialnum2)
			throw std::logic_error("Properties: wrong common property found by label");
#endif
		if(known->second.cast!=0) {
			serialnum1=known->second.serialnum1;
			serialnum2=known->second.serialnum2;
			}
		return static_cast<const T *>(known->second.cast);
		}

	template<class T>
	const T* Properties::get_pair(Ex::iterator it1, Ex::iterator it2, int& serialnum1, int& serialnum2, bool ignore_parent_rel) const
		{
		const T* ret1=0;
		bool found=false;

		bool inherits1=false, inherits2=false;
		std::pair<property_map_t::const_iterator, property_map_t::const_iterator> pit1=props.equal_range(it1->name_only());
		std::pair<property_map_t::const_iterator, property_map_t::const_iterator> pit2=props.equal_range(it2->name_only());

		property_map_t::const_iterator walk1=pit1.first;
		while(walk1!=pit1.second) {
			// Only entries with a property of type T, or an inheriting one, can
			// affect the result, so check that before the (expensive) pattern match.
			const property *prop1=(*walk1).second.second;
			ret1=property_cast<T>(prop1);
			bool inherit1=(property_cast<PropertyInherit>(prop1)!=0);
			if((ret1 || inherit1) && (*walk1).second.first->match(*this, it1, ignore_parent_rel)) { // match for object 1 found
				if(ret1) { // property of the right type found for object 1
					property_map_t::const_iterator walk2=pit2.first;
					while(walk2!=pit2.second) {
						// Accept if properties are the same and patterns are not. Compare
						// the properties before matching the pattern for object 2.
						if((*walk2).second.second==prop1 && walk1!=walk2 &&
						      (*walk2).second.first->match(*this, it2, ignore_parent_rel)) { // match for object 2 found
							serialnum1=serial_number( (*walk1).second.second, (*walk1).second.first );
							serialnum2=serial_number( (*walk2).second.second, (*walk2).second.first );
							found=true;
							goto done;
							}
						if(property_cast<PropertyInherit>((*walk2).second.second))
							inherits2=true;
						++walk2;
						}
					}
				if(inherit1)
					inherits1=true;
				}
			++walk1;
			}

		// If no property was found, figure out whether a property is inherited from a child node.
		if(!found && (inherits1 || inherits2)) {
			Ex::sibling_iterator sib1, sib2;
			if(inherits1) sib1=it1.begin();
			else          sib1=it1;
			bool keepgoing1=true;
			do {    // 1
				bool keepgoing2=true;
				if(inherits2) sib2=it2.begin();
				else          sib2=it2;
				do { // 2
					const T* tmp=get<T>((Ex::iterator)(sib1), (Ex::iterator)(sib2), serialnum1, serialnum2, ignore_parent_rel);
					if(tmp) {
						ret1=tmp;
						found=true;
						goto done;
						}
					if(!inherits2 || ++sib2==it2.end())
						keepgoing2=false;
					}
				while(keepgoing2);
				if(!inherits1 || ++sib1==it1.end())
					keepgoing1=false;
				}
			while(keepgoing1);
			}

done:
		if(!found) ret1=0;
		return ret1;
		}

	template<class T>
	Ex::iterator Properties::head(Ex::iterator it, bool ignore_parent_rel) const
		{
		Ex::iterator dn=it;
		for(;;) {
			if(get<PropertyInherit>(dn, ignore_parent_rel)) {
				dn=dn.begin();
				}
			else {
				assert(get<T>(dn));
				break;
				}
			}
		return dn;
		}

	}
