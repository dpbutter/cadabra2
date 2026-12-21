
#include "Storage.hh"
#include "Props.hh"

namespace cadabra {

	class ExLabeller : public SubtreeLabeller<str_node, pattern_t> {

	public:
		ExLabeller(Properties& props) : props_(props) {}

		/**
		 * Return the label for a node
		 */
		pattern_t label(Ex::tree_node* node) override {
			return 0;
		}

	private:
		// PatternLabeller must know properties
		Properties& props_;
	};

}
